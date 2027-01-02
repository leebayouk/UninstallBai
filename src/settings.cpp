#include "settings.hpp"
#include "logic.hpp"
#include "win_utils.hpp"

#include <Windows.h>
#include <shellapi.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace ub {

namespace {

std::wstring get_ini_path() {
    return get_app_dir() + L"\\uninstallbai.ini";
}

std::wstring get_history_path() {
    return get_app_dir() + L"\\uninstallbai_history.log";
}

std::string now_timestamp() {
    std::time_t t = std::time(nullptr);
    std::tm tm_val{};
    localtime_s(&tm_val, &t);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
                  tm_val.tm_year + 1900, tm_val.tm_mon + 1, tm_val.tm_mday,
                  tm_val.tm_hour, tm_val.tm_min, tm_val.tm_sec);
    return buf;
}

} // namespace

std::wstring get_app_dir() {
    std::wstring self = get_self_exe_path();
    if (self.empty()) return L".";
    return fs::path(self).parent_path().wstring();
}

AppSettings load_settings() {
    AppSettings s;
    std::ifstream ifs{ fs::path(get_ini_path()) };
    if (!ifs.is_open()) return s;

    bool has_x = false;
    bool has_y = false;
    std::string line;
    while (std::getline(ifs, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        std::string v = line.substr(eq + 1);

        if (k == "window_x")             { s.window_x = std::clamp(std::atoi(v.c_str()), -16000, 16000); has_x = true; }
        else if (k == "window_y")        { s.window_y = std::clamp(std::atoi(v.c_str()), -16000, 16000); has_y = true; }
        else if (k == "window_w")        s.window_w = std::clamp(std::atoi(v.c_str()), 860, 3840);
        else if (k == "window_h")        s.window_h = std::clamp(std::atoi(v.c_str()), 520, 2160);
        else if (k == "drawer_w")        s.drawer_w = std::clamp(std::atoi(v.c_str()), 310, 520);
        else if (k == "sort_col")        s.sort_col = std::clamp(std::atoi(v.c_str()), 0, 3);
        else if (k == "sort_asc")        s.sort_asc = (v != "0");
        else if (k == "compact")         s.compact_density = (v != "0");
        else if (k == "recycle")         s.use_recycle_bin = (v != "0");
        else if (k == "quiet_batch")     s.quiet_batch = (v != "0");
        else if (k == "dblclick_uninst") s.double_click_uninstall = (v == "1");
        else if (k == "accent")          s.accent_preset = std::clamp(std::atoi(v.c_str()), 0, 4);
        else if (k == "protected" && !v.empty()) {
            s.protected_ids.insert(v);
        } else if (k == "portable_dir" && !v.empty()) {
            if (std::find(s.custom_portable_dirs.begin(), s.custom_portable_dirs.end(), v) == s.custom_portable_dirs.end()) {
                s.custom_portable_dirs.push_back(v);
            }
        } else if (k == "note") {
            size_t tab = v.find('\t');
            if (tab != std::string::npos && tab > 0) {
                std::string id = v.substr(0, tab);
                std::string text = v.substr(tab + 1);
                if (!text.empty()) {
                    s.app_notes[id] = text;
                }
            }
        }
    }
    s.has_window_pos = (has_x && has_y);
    return s;
}

bool save_settings(const AppSettings& s) {
    std::ofstream ofs{ fs::path(get_ini_path()), std::ios::binary | std::ios::trunc };
    if (!ofs.is_open()) return false;
    if (s.has_window_pos) {
        ofs << "window_x=" << s.window_x << "\n"
            << "window_y=" << s.window_y << "\n";
    }
    ofs << "window_w=" << s.window_w << "\n"
        << "window_h=" << s.window_h << "\n"
        << "drawer_w=" << s.drawer_w << "\n"
        << "sort_col=" << s.sort_col << "\n"
        << "sort_asc=" << (s.sort_asc ? 1 : 0) << "\n"
        << "compact=" << (s.compact_density ? 1 : 0) << "\n"
        << "recycle=" << (s.use_recycle_bin ? 1 : 0) << "\n"
        << "quiet_batch=" << (s.quiet_batch ? 1 : 0) << "\n"
        << "dblclick_uninst=" << (s.double_click_uninstall ? 1 : 0) << "\n"
        << "accent=" << s.accent_preset << "\n";

    for (const auto& pid : s.protected_ids) {
        if (!pid.empty()) ofs << "protected=" << sanitize_field(pid) << "\n";
    }
    for (const auto& dir : s.custom_portable_dirs) {
        if (!dir.empty()) ofs << "portable_dir=" << sanitize_field(dir) << "\n";
    }
    for (const auto& [id, note] : s.app_notes) {
        if (!id.empty() && !note.empty()) {
            ofs << "note=" << sanitize_field(id) << "\t" << sanitize_field(note) << "\n";
        }
    }
    return ofs.good();
}

std::vector<HistoryEntry> load_history() {
    std::vector<HistoryEntry> entries;
    std::ifstream ifs{ fs::path(get_history_path()) };
    if (!ifs.is_open()) return entries;

    std::string line;
    while (std::getline(ifs, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;

        std::stringstream ss(line);
        std::string ts, act, tgt, bytes_str, bkp;
        if (!std::getline(ss, ts, '\t')) continue;
        if (!std::getline(ss, act, '\t')) continue;
        if (!std::getline(ss, tgt, '\t')) continue;
        std::getline(ss, bytes_str, '\t');
        std::getline(ss, bkp, '\t');

        HistoryEntry e;
        e.timestamp = ts;
        e.action = act;
        e.target = tgt;
        e.freed_bytes = bytes_str.empty() ? 0ULL : std::strtoull(bytes_str.c_str(), nullptr, 10);
        e.backup_path = bkp;
        entries.push_back(std::move(e));
    }

    std::reverse(entries.begin(), entries.end());
    return entries;
}

void append_history(const std::string& action, const std::string& target, uint64_t freed_bytes, const std::string& backup_path) {
    std::ofstream ofs{ fs::path(get_history_path()), std::ios::binary | std::ios::app };
    if (!ofs.is_open()) return;
    ofs << now_timestamp() << "\t"
        << sanitize_field(action) << "\t"
        << sanitize_field(target) << "\t"
        << freed_bytes << "\t"
        << sanitize_field(backup_path) << "\n";
}

std::string backup_registry_key_to_file(const std::string& reg_full_path, const std::string& label, bool is_wow32) {
    if (reg_full_path.empty()) return {};

    std::wstring backup_dir = get_app_dir() + L"\\uninstallbai_backups";
    std::error_code ec;
    fs::create_directories(fs::path(backup_dir), ec);

    std::time_t t = std::time(nullptr);
    std::tm tm_val{};
    localtime_s(&tm_val, &t);
    char ts[32];
    std::snprintf(ts, sizeof(ts), "%04d%02d%02d_%02d%02d%02d",
                  tm_val.tm_year + 1900, tm_val.tm_mon + 1, tm_val.tm_mday,
                  tm_val.tm_hour, tm_val.tm_min, tm_val.tm_sec);

    static std::atomic<uint32_t> s_backup_seq{0};
    uint32_t seq = s_backup_seq.fetch_add(1, std::memory_order_relaxed) + 1;
    std::wstring out_file = backup_dir + L"\\" + utf8_to_wide(make_unique_backup_stem(label, ts, seq) + ".reg");
    std::wstring cmd = L"reg.exe export \"" + utf8_to_wide(reg_full_path) + L"\" \"" + out_file + L"\" /y";
    if (is_wow32) {
        cmd += L" /reg:32";
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};

    if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        DWORD wait_res = WaitForSingleObject(pi.hProcess, 4000);
        DWORD exit_code = 1;
        if (wait_res == WAIT_TIMEOUT) {
            TerminateProcess(pi.hProcess, 1);
        } else {
            GetExitCodeProcess(pi.hProcess, &exit_code);
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        if (exit_code == 0 && fs::exists(fs::path(out_file), ec)) {
            return wide_to_utf8(out_file);
        }
    }
    return {};
}

bool restore_registry_backup(const std::string& reg_file_path) {
    if (reg_file_path.empty()) return false;
    std::wstring wpath = utf8_to_wide(reg_file_path);
    if (GetFileAttributesW(wpath.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
    std::wstring params = L"import \"" + wpath + L"\"";
    HINSTANCE res = ShellExecuteW(nullptr, L"runas", L"reg.exe", params.c_str(), nullptr, SW_HIDE);
    return reinterpret_cast<intptr_t>(res) > 32;
}


void clear_disk_caches() {
    std::error_code ec;
    fs::remove(fs::path(get_app_dir() + L"\\uninstallbai_size_cache.dat"), ec);
    fs::remove_all(fs::path(get_app_dir() + L"\\uninstallbai_icon_cache"), ec);
}

} // namespace ub
