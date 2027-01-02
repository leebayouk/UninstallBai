#include "size_scanner.hpp"
#include "logic.hpp"
#include "settings.hpp"
#include "win_utils.hpp"

#include <Windows.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <unordered_map>

namespace fs = std::filesystem;

namespace ub {

namespace {

bool is_unsafe_size_root(const std::wstring& wpath) {
    std::string utf8 = wide_to_utf8(wpath);
    if (is_protected_path_utf8(utf8)) return true;
    std::string lower = normalize_path_key(utf8);
    return lower.find("\\programdata\\package cache") != std::string::npos;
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

    const std::string* candidates[2] = { &app.display_icon, &app.uninstall_string };
    for (const std::string* src : candidates) {
        if (src->empty()) continue;
        std::string expanded = wide_to_utf8(expand_env_w(utf8_to_wide(*src)));
        std::wstring exe = utf8_to_wide(extract_exe_path_utf8(expanded, false));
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

uint64_t get_dir_mtime(const std::wstring& dir) {
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(dir.c_str(), GetFileExInfoStandard, &fad)) return 0;
    return (static_cast<uint64_t>(fad.ftLastWriteTime.dwHighDateTime) << 32) |
           static_cast<uint64_t>(fad.ftLastWriteTime.dwLowDateTime);
}

std::wstring get_size_cache_path() {
    return get_app_dir() + L"\\uninstallbai_size_cache.dat";
}

std::unordered_map<std::string, SizeCacheEntry> load_size_cache() {
    std::unordered_map<std::string, SizeCacheEntry> map;
    std::ifstream ifs{ fs::path(get_size_cache_path()) };
    if (!ifs.is_open()) return map;
    std::string line;
    while (std::getline(ifs, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::string k;
        SizeCacheEntry e;
        if (parse_size_cache_line(line, k, e)) {
            map[std::move(k)] = e;
        }
    }
    return map;
}

void save_size_cache(const std::unordered_map<std::string, SizeCacheEntry>& map) {
    std::ofstream ofs{ fs::path(get_size_cache_path()), std::ios::binary | std::ios::trunc };
    if (!ofs.is_open()) return;
    for (const auto& [k, e] : map) {
        if (!k.empty() && e.size_kb > 0) {
            ofs << format_size_cache_line(k, e) << "\n";
        }
    }
}

} // namespace

SizeScanner::~SizeScanner() {
    cancel_.store(true, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        shutdown_ = true;
        has_pending_ = false;
        pending_tasks_.clear();
        queue_.clear();
    }
    cv_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
}

void SizeScanner::stop() {
    generation_.fetch_add(1, std::memory_order_acq_rel);
    cancel_.store(true, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        has_pending_ = false;
        pending_tasks_.clear();
        queue_.clear();
    }
    running_.store(false, std::memory_order_release);
}

void SizeScanner::start(const std::vector<InstalledApp>& apps) {
    std::vector<Task> tasks;
    tasks.reserve(64);

    for (const auto& app : apps) {
        if (app.estimated_size_kb > 0 || app.is_orphan) continue;
        std::wstring dir = resolve_scan_dir(app);
        if (!dir.empty()) {
            tasks.push_back(Task{ app.id, std::move(dir) });
        }
    }

    generation_.fetch_add(1, std::memory_order_acq_rel);
    cancel_.store(true, std::memory_order_release);

    if (tasks.empty()) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            has_pending_ = false;
            pending_tasks_.clear();
            queue_.clear();
        }
        completed_.store(0, std::memory_order_relaxed);
        total_.store(0, std::memory_order_relaxed);
        running_.store(false, std::memory_order_release);
        return;
    }

    completed_.store(0, std::memory_order_relaxed);
    total_.store(static_cast<int>(tasks.size()), std::memory_order_relaxed);
    running_.store(true, std::memory_order_release);

    {
        std::lock_guard<std::mutex> lock(mutex_);
        queue_.clear();
        pending_tasks_ = std::move(tasks);
        has_pending_ = true;
        if (!worker_.joinable()) {
            shutdown_ = false;
            worker_ = std::thread(&SizeScanner::worker_loop, this);
        }
    }
    cv_.notify_one();
}

void SizeScanner::worker_loop() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

    for (;;) {
        std::vector<Task> tasks;
        uint64_t my_gen = 0;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this]() { return shutdown_ || has_pending_; });
            if (shutdown_) break;
            tasks = std::move(pending_tasks_);
            has_pending_ = false;
            my_gen = generation_.load(std::memory_order_acquire);
            cancel_.store(false, std::memory_order_release);
        }

        auto disk_cache = load_size_cache();
        bool cache_dirty = false;

        for (const auto& task : tasks) {
            if (cancel_.load(std::memory_order_acquire) ||
                generation_.load(std::memory_order_acquire) != my_gen) {
                break;
            }

            std::string key = to_lower_ascii(wide_to_utf8(task.dir));
            uint64_t mtime = get_dir_mtime(task.dir);
            auto it = disk_cache.find(key);
            if (mtime > 0 && it != disk_cache.end() && it->second.mtime == mtime && it->second.size_kb > 0) {
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    if (generation_.load(std::memory_order_acquire) == my_gen) {
                        queue_.push_back(SizeResult{ task.id, it->second.size_kb });
                    }
                }
                completed_.fetch_add(1, std::memory_order_relaxed);
                continue;
            }

            uint64_t bytes = measure_dir_bytes(task.dir, cancel_);
            if (cancel_.load(std::memory_order_acquire) ||
                generation_.load(std::memory_order_acquire) != my_gen) {
                break;
            }

            uint64_t kb = (bytes > 0) ? std::max<uint64_t>(1ULL, (bytes + 512ULL) / 1024ULL) : 0ULL;
            if (kb > 0) {
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    if (generation_.load(std::memory_order_acquire) == my_gen) {
                        queue_.push_back(SizeResult{ task.id, kb });
                    }
                }
                if (mtime > 0) {
                    disk_cache[key] = SizeCacheEntry{ mtime, kb };
                    cache_dirty = true;
                }
            }
            completed_.fetch_add(1, std::memory_order_relaxed);
        }

        // Persist already-measured folder sizes even when preempted by a refresh
        if (cache_dirty) {
            save_size_cache(disk_cache);
        }

        if (generation_.load(std::memory_order_acquire) == my_gen) {
            running_.store(false, std::memory_order_release);
        }
    }
}

bool SizeScanner::poll_results(std::vector<SizeResult>& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (queue_.empty()) return false;
    out.swap(queue_);
    return true;
}

} // namespace ub
