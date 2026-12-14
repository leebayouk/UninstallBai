#include "size_scanner.hpp"
#include "registry_scanner.hpp"

#include <Windows.h>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <unordered_set>

namespace fs = std::filesystem;

namespace sb {

namespace {

std::string to_lower_ascii(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

bool is_unsafe_size_root(const std::wstring& wpath) {
    std::string lower = to_lower_ascii(wide_to_utf8(wpath));
    while (lower.size() > 3 && (lower.back() == '\\' || lower.back() == '/')) {
        lower.pop_back();
    }
    if (lower.size() <= 5) return true;

    std::string tail = (lower.size() >= 2 && lower[1] == ':') ? lower.substr(2) : lower;
    static const std::unordered_set<std::string> kBlockedExact = {
        "\\windows", "\\windows\\system32", "\\windows\\syswow64",
        "\\program files", "\\program files (x86)",
        "\\program files\\common files", "\\program files (x86)\\common files",
        "\\program files\\windowsapps",
        "\\programdata", "\\programdata\\package cache",
        "\\users", "\\perflogs", "\\recovery"
    };
    if (kBlockedExact.contains(tail)) return true;

    if (lower.find("\\windows\\system32") != std::string::npos ||
        lower.find("\\windows\\syswow64") != std::string::npos ||
        lower.find("\\windows\\winsxs") != std::string::npos ||
        lower.find("\\programdata\\package cache") != std::string::npos) {
        return true;
    }
    return false;
}

std::wstring extract_exe_path(const std::string& raw_utf8) {
    if (raw_utf8.empty()) return {};
    std::wstring s = utf8_to_wide(raw_utf8);
    if (s.find(L'%') != std::wstring::npos) {
        DWORD needed = ExpandEnvironmentStringsW(s.c_str(), nullptr, 0);
        if (needed > 1) {
            std::wstring exp(needed, L'\0');
            if (ExpandEnvironmentStringsW(s.c_str(), exp.data(), needed) > 0) {
                while (!exp.empty() && exp.back() == L'\0') exp.pop_back();
                s = std::move(exp);
            }
        }
    }

    // Strip trailing icon index ",0" if present
    size_t comma = s.rfind(L',');
    if (comma != std::wstring::npos && comma + 1 < s.size()) {
        wchar_t ch = s[comma + 1];
        if (ch == L'-' || iswdigit(ch)) {
            s = s.substr(0, comma);
        }
    }

    std::wstring path;
    while (!s.empty() && s.front() == L' ') s.erase(s.begin());
    if (!s.empty() && s.front() == L'"') {
        size_t q = s.find(L'"', 1);
        if (q != std::wstring::npos) path = s.substr(1, q - 1);
    } else {
        std::wstring lower = s;
        for (wchar_t& c : lower) c = static_cast<wchar_t>(towlower(c));
        size_t exe = lower.find(L".exe");
        if (exe != std::wstring::npos) {
            path = s.substr(0, exe + 4);
        }
    }
    return path;
}

bool is_dedicated_app_parent(const fs::path& dir) {
    if (!dir.has_parent_path()) return false;
    std::string parent_name = to_lower_ascii(wide_to_utf8(dir.parent_path().filename().wstring()));
    return parent_name == "program files" ||
           parent_name == "program files (x86)" ||
           parent_name == "local" ||
           parent_name == "programs";
}

std::wstring resolve_scan_dir(const InstalledApp& app) {
    if (!app.install_location.empty()) {
        std::wstring wloc = utf8_to_wide(app.install_location);
        if (!is_unsafe_size_root(wloc)) {
            DWORD attr = GetFileAttributesW(wloc.c_str());
            if (attr != INVALID_FILE_ATTRIBUTES &&
                (attr & FILE_ATTRIBUTE_DIRECTORY) &&
                !(attr & FILE_ATTRIBUTE_REPARSE_POINT)) {
                return wloc;
            }
        }
    }

    // Safe fallback for apps with blank InstallLocation (e.g. Dev-C++, portable/NSIS apps)
    const std::string* candidates[2] = { &app.display_icon, &app.uninstall_string };
    for (const std::string* src : candidates) {
        std::wstring exe = extract_exe_path(*src);
        if (exe.empty()) continue;

        fs::path p(exe);
        if (!p.has_parent_path()) continue;
        fs::path dir = p.parent_path();
        if (!is_dedicated_app_parent(dir)) continue;

        std::wstring wdir = dir.wstring();
        if (is_unsafe_size_root(wdir)) continue;
        DWORD attr = GetFileAttributesW(wdir.c_str());
        if (attr != INVALID_FILE_ATTRIBUTES &&
            (attr & FILE_ATTRIBUTE_DIRECTORY) &&
            !(attr & FILE_ATTRIBUTE_REPARSE_POINT)) {
            return wdir;
        }
    }

    return {};
}

uint64_t measure_dir_bytes(const std::wstring& root, const std::atomic<bool>& cancel) {
    uint64_t total_bytes = 0;
    int visited_files = 0;
    constexpr int kMaxFiles = 40000;
    constexpr int kMaxDirs = 8000;
    int visited_dirs = 0;

    auto start_tp = std::chrono::steady_clock::now();

    std::vector<std::wstring> stack;
    stack.reserve(64);
    stack.push_back(root);

    while (!stack.empty() && !cancel.load(std::memory_order_relaxed)) {
        if (visited_files >= kMaxFiles || visited_dirs >= kMaxDirs) break;
        if ((visited_dirs & 31) == 0) {
            auto elapsed = std::chrono::steady_clock::now() - start_tp;
            if (elapsed > std::chrono::milliseconds(1500)) break;
        }

        std::wstring cur = std::move(stack.back());
        stack.pop_back();
        ++visited_dirs;

        std::wstring pattern = cur;
        if (!pattern.empty() && pattern.back() != L'\\') {
            pattern.push_back(L'\\');
        }
        pattern.push_back(L'*');

        WIN32_FIND_DATAW ffd{};
        HANDLE h = FindFirstFileExW(
            pattern.c_str(),
            FindExInfoBasic,
            &ffd,
            FindExSearchNameMatch,
            nullptr,
            FIND_FIRST_EX_LARGE_FETCH
        );
        if (h == INVALID_HANDLE_VALUE) continue;

        do {
            if (cancel.load(std::memory_order_relaxed)) break;

            if (ffd.cFileName[0] == L'.' &&
                (ffd.cFileName[1] == L'\0' || (ffd.cFileName[1] == L'.' && ffd.cFileName[2] == L'\0'))) {
                continue;
            }
            if (ffd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                continue;
            }

            if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (visited_dirs + static_cast<int>(stack.size()) < kMaxDirs) {
                    std::wstring next = cur;
                    if (!next.empty() && next.back() != L'\\') next.push_back(L'\\');
                    next += ffd.cFileName;
                    stack.push_back(std::move(next));
                }
            } else {
                uint64_t sz = (static_cast<uint64_t>(ffd.nFileSizeHigh) << 32) |
                              static_cast<uint64_t>(ffd.nFileSizeLow);
                total_bytes += sz;
                if (++visited_files >= kMaxFiles) break;
            }
        } while (FindNextFileW(h, &ffd));

        FindClose(h);
    }

    return total_bytes;
}

} // namespace

SizeScanner::~SizeScanner() {
    stop();
}

void SizeScanner::stop() {
    cancel_.store(true, std::memory_order_release);
    if (worker_.joinable()) {
        worker_.join();
    }
    running_.store(false, std::memory_order_release);
    std::lock_guard<std::mutex> lock(mutex_);
    queue_.clear();
}

void SizeScanner::start(const std::vector<InstalledApp>& apps) {
    stop();

    std::vector<Task> tasks;
    tasks.reserve(64);

    for (const auto& app : apps) {
        if (app.estimated_size_kb > 0 || app.is_orphan) continue;
        std::wstring dir = resolve_scan_dir(app);
        if (!dir.empty()) {
            tasks.push_back(Task{ app.id, std::move(dir) });
        }
    }

    if (tasks.empty()) {
        completed_.store(0, std::memory_order_relaxed);
        total_.store(0, std::memory_order_relaxed);
        running_.store(false, std::memory_order_release);
        return;
    }

    cancel_.store(false, std::memory_order_release);
    completed_.store(0, std::memory_order_relaxed);
    total_.store(static_cast<int>(tasks.size()), std::memory_order_relaxed);
    running_.store(true, std::memory_order_release);

    worker_ = std::thread(&SizeScanner::worker_loop, this, std::move(tasks));
}

void SizeScanner::worker_loop(std::vector<Task> tasks) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

    for (const auto& task : tasks) {
        if (cancel_.load(std::memory_order_acquire)) break;

        uint64_t bytes = measure_dir_bytes(task.dir, cancel_);
        if (cancel_.load(std::memory_order_acquire)) break;

        uint64_t kb = (bytes > 0) ? std::max<uint64_t>(1ULL, (bytes + 512ULL) / 1024ULL) : 0ULL;
        if (kb > 0) {
            std::lock_guard<std::mutex> lock(mutex_);
            queue_.push_back(SizeResult{ task.id, kb });
        }
        completed_.fetch_add(1, std::memory_order_relaxed);
    }

    running_.store(false, std::memory_order_release);
}

bool SizeScanner::poll_results(std::vector<SizeResult>& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (queue_.empty()) return false;
    out.swap(queue_);
    return true;
}

} // namespace sb
