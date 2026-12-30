#include "leftover_scanner.hpp"
#include "logic.hpp"
#include "settings.hpp"
#include "win_utils.hpp"

#include <ShlObj.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <unordered_set>

namespace fs = std::filesystem;

namespace ub {

namespace {

bool is_protected_path(const std::wstring& wpath) {
    return is_protected_path_utf8(wide_to_utf8(wpath));
}

std::vector<std::string> build_search_tokens(const InstalledApp& app) {
    std::string leaf;
    if (!app.install_location.empty() && !is_protected_path_utf8(app.install_location)) {
        fs::path p(utf8_to_wide(app.install_location));
        if (p.has_filename()) leaf = wide_to_utf8(p.filename().wstring());
    }
    return build_app_search_tokens(app.name, leaf);
}

uint64_t compute_directory_size(const fs::path& dir, const std::atomic<bool>& cancel, int max_files = 4000) {
    uint64_t total = 0;
    int visited_files = 0;
    int visited_dirs = 0;
    constexpr int kMaxDirs = 1500;
    auto start_tp = std::chrono::steady_clock::now();

    std::vector<std::wstring> stack;
    stack.reserve(32);
    stack.push_back(dir.wstring());

    while (!stack.empty() && !cancel.load(std::memory_order_relaxed)) {
        if (visited_files >= max_files || visited_dirs >= kMaxDirs) break;
        if ((visited_dirs & 15) == 0) {
            if (std::chrono::steady_clock::now() - start_tp > std::chrono::milliseconds(600)) break;
        }

        std::wstring cur = std::move(stack.back());
        stack.pop_back();
        ++visited_dirs;

        std::wstring pattern = cur;
        if (!pattern.empty() && pattern.back() != L'\\') pattern.push_back(L'\\');
        pattern.push_back(L'*');

        WIN32_FIND_DATAW ffd{};
        HANDLE h = FindFirstFileExW(
            pattern.c_str(), FindExInfoBasic, &ffd, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH
        );
        if (h == INVALID_HANDLE_VALUE) continue;

        do {
            if (cancel.load(std::memory_order_relaxed)) break;
            if (ffd.cFileName[0] == L'.' &&
                (ffd.cFileName[1] == L'\0' || (ffd.cFileName[1] == L'.' && ffd.cFileName[2] == L'\0'))) {
                continue;
            }
            if (ffd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;

            if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (visited_dirs + static_cast<int>(stack.size()) < kMaxDirs) {
                    std::wstring next = cur;
                    if (!next.empty() && next.back() != L'\\') next.push_back(L'\\');
                    next += ffd.cFileName;
                    stack.push_back(std::move(next));
                }
            } else {
                total += (static_cast<uint64_t>(ffd.nFileSizeHigh) << 32) | static_cast<uint64_t>(ffd.nFileSizeLow);
                if (++visited_files >= max_files) break;
            }
        } while (FindNextFileW(h, &ffd));

        FindClose(h);
    }
    return total;
}

void scan_directory_level(
    const fs::path& root,
    const std::vector<std::string>& tokens,
    const std::string& label,
    bool shortcuts_only,
    const std::vector<std::string>& other_install_dirs,
    std::vector<LeftoverItem>& out,
    std::unordered_set<std::string>& seen_paths,
    ScanProgress& progress
) {
    if (root.empty() || progress.cancel.load()) return;
    std::error_code ec;
    if (!fs::exists(root, ec) || !fs::is_directory(root, ec)) return;

    for (const auto& entry : fs::directory_iterator(root, fs::directory_options::skip_permission_denied, ec)) {
        if (progress.cancel.load()) return;

        DWORD attr = GetFileAttributesW(entry.path().c_str());
        if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        if (is_protected_path(entry.path().wstring())) continue;

        bool is_dir = (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
        std::string name = wide_to_utf8(entry.path().filename().wstring());
        if (shortcuts_only) {
            if (is_dir || !to_lower_ascii(name).ends_with(".lnk")) continue;
        }

        int conf = match_leftover_confidence(name, tokens);
        if (conf == 0) continue;

        std::string full_path = wide_to_utf8(entry.path().wstring());
        if (is_path_owned_by_other_app(full_path, other_install_dirs)) continue;
        if (!seen_paths.insert(to_lower_ascii(full_path)).second) continue;

        LeftoverItem item;
        item.confidence = (conf == 2) ? LeftoverConfidence::High : LeftoverConfidence::Medium;
        item.selected = (conf == 2);
        item.path = full_path;
        item.detail = label;
        if (is_dir) {
            item.kind = LeftoverKind::Directory;
            item.size_bytes = compute_directory_size(entry.path(), progress.cancel);
        } else {
            item.kind = LeftoverKind::File;
            item.size_bytes = entry.file_size(ec);
        }
        out.push_back(std::move(item));
        progress.found_count.fetch_add(1);
    }
}

void scan_registry_software(
    HKEY root,
    const wchar_t* base_subkey,
    REGSAM sam_view,
    const std::string& hive_prefix,
    const std::vector<std::string>& tokens,
    std::vector<LeftoverItem>& out,
    std::unordered_set<std::string>& seen_keys,
    ScanProgress& progress
) {
    if (progress.cancel.load()) return;

    HKEY key = nullptr;
    if (RegOpenKeyExW(root, base_subkey, 0, KEY_READ | sam_view, &key) != ERROR_SUCCESS) return;

    DWORD count = 0, max_len = 0;
    if (RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, &count, &max_len,
                         nullptr, nullptr, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS) {
        if (count > 8192) count = 8192;
        std::wstring buf(max_len + 2, L'\0');
        for (DWORD i = 0; i < count && !progress.cancel.load(); ++i) {
            DWORD len = static_cast<DWORD>(buf.size());
            if (RegEnumKeyExW(key, i, buf.data(), &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) continue;

            std::string sub_utf8 = wide_to_utf8(std::wstring(buf.data(), len));
            int conf = match_leftover_confidence(sub_utf8, tokens);
            if (conf == 0) continue;

            std::string full = hive_prefix + "\\" + sub_utf8;
            if (!seen_keys.insert(to_lower_ascii(full)).second) continue;

            LeftoverItem item;
            item.kind = LeftoverKind::RegistryKey;
            item.confidence = (conf == 2) ? LeftoverConfidence::High : LeftoverConfidence::Medium;
            item.selected = (conf == 2);
            item.path = wide_to_utf8(base_subkey) + "\\" + sub_utf8;
            item.detail = hive_prefix;
            item.reg_root = root;
            item.reg_view = sam_view;
            out.push_back(std::move(item));
            progress.found_count.fetch_add(1);
        }
    }
    RegCloseKey(key);
}

void scan_services_leftovers(
    const std::vector<std::string>& tokens,
    std::vector<LeftoverItem>& out,
    std::unordered_set<std::string>& seen_regs,
    ScanProgress& progress
) {
    if (progress.cancel.load()) return;
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services", 0, KEY_READ | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS) {
        return;
    }

    DWORD count = 0, max_len = 0;
    if (RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, &count, &max_len,
                         nullptr, nullptr, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS) {
        if (count > 4096) count = 4096;
        std::wstring buf(max_len + 2, L'\0');
        for (DWORD i = 0; i < count && !progress.cancel.load(); ++i) {
            DWORD len = static_cast<DWORD>(buf.size());
            if (RegEnumKeyExW(key, i, buf.data(), &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) continue;
            std::wstring svc_w(buf.data(), len);
            std::string svc_name = wide_to_utf8(svc_w);
            if (match_leftover_confidence(svc_name, tokens) == 0) continue;

            HKEY svc_key = nullptr;
            bool skip = false;
            if (RegOpenKeyExW(key, svc_w.c_str(), 0, KEY_READ | KEY_WOW64_64KEY, &svc_key) == ERROR_SUCCESS) {
                DWORD type = 0, sz = 0;
                if (RegQueryValueExW(svc_key, L"ImagePath", nullptr, &type, nullptr, &sz) == ERROR_SUCCESS &&
                    (type == REG_SZ || type == REG_EXPAND_SZ) && sz >= sizeof(wchar_t)) {
                    std::wstring img(sz / sizeof(wchar_t), L'\0');
                    if (RegQueryValueExW(svc_key, L"ImagePath", nullptr, &type, reinterpret_cast<LPBYTE>(img.data()), &sz) == ERROR_SUCCESS) {
                        std::string img_low = to_lower_ascii(wide_to_utf8(img));
                        if (img_low.find("system32\\") != std::string::npos ||
                            img_low.find("syswow64\\") != std::string::npos ||
                            img_low.find("drivers\\") != std::string::npos) {
                            skip = true;
                        }
                    }
                }
                RegCloseKey(svc_key);
            }
            if (skip) continue;

            if (!seen_regs.insert("service\\" + to_lower_ascii(svc_name)).second) continue;

            LeftoverItem item;
            item.kind = LeftoverKind::Service;
            item.confidence = LeftoverConfidence::Low;
            item.path = svc_name;
            item.detail = "Windows Service";
            item.reg_root = HKEY_LOCAL_MACHINE;
            item.reg_view = KEY_WOW64_64KEY;
            item.selected = false;
            out.push_back(std::move(item));
            progress.found_count.fetch_add(1);
        }
    }
    RegCloseKey(key);
}

void scan_scheduled_tasks_leftovers(
    const std::vector<std::string>& tokens,
    std::vector<LeftoverItem>& out,
    std::unordered_set<std::string>& seen_paths,
    ScanProgress& progress
) {
    if (progress.cancel.load()) return;
    std::wstring sys_dir = get_known_folder_w(FOLDERID_System);
    fs::path tasks_root = sys_dir.empty() ? fs::path(L"C:\\Windows\\System32\\Tasks") : (fs::path(sys_dir) / L"Tasks");
    std::error_code ec;
    if (!fs::exists(tasks_root, ec) || !fs::is_directory(tasks_root, ec)) return;

    for (const auto& entry : fs::directory_iterator(tasks_root, fs::directory_options::skip_permission_denied, ec)) {
        if (progress.cancel.load()) break;
        std::string name = wide_to_utf8(entry.path().filename().wstring());
        if (to_lower_ascii(name) == "microsoft") continue;

        if (entry.is_regular_file(ec)) {
            if (match_leftover_confidence(name, tokens) == 0) continue;
            std::string task_name = "\\" + name;
            if (!seen_paths.insert("task\\" + to_lower_ascii(task_name)).second) continue;

            LeftoverItem item;
            item.kind = LeftoverKind::ScheduledTask;
            item.confidence = LeftoverConfidence::Low;
            item.path = task_name;
            item.detail = "Scheduled Task";
            item.selected = false;
            out.push_back(std::move(item));
            progress.found_count.fetch_add(1);
        } else if (entry.is_directory(ec) && match_leftover_confidence(name, tokens) > 0) {
            for (const auto& sub : fs::directory_iterator(entry.path(), fs::directory_options::skip_permission_denied, ec)) {
                if (!sub.is_regular_file(ec)) continue;
                std::string task_name = "\\" + name + "\\" + wide_to_utf8(sub.path().filename().wstring());
                if (!seen_paths.insert("task\\" + to_lower_ascii(task_name)).second) continue;

                LeftoverItem item;
                item.kind = LeftoverKind::ScheduledTask;
                item.confidence = LeftoverConfidence::Low;
                item.path = task_name;
                item.detail = "Scheduled Task";
                item.selected = false;
                out.push_back(std::move(item));
                progress.found_count.fetch_add(1);
            }
        }
    }
}

bool delete_windows_service(const std::string& service_name) {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) return false;
    SC_HANDLE svc = OpenServiceW(scm, utf8_to_wide(service_name).c_str(), SERVICE_STOP | DELETE);
    bool ok = false;
    if (svc) {
        SERVICE_STATUS st{};
        ControlService(svc, SERVICE_CONTROL_STOP, &st);
        ok = (DeleteService(svc) != FALSE);
        CloseServiceHandle(svc);
    }
    CloseServiceHandle(scm);
    return ok;
}

bool delete_scheduled_task(const std::string& task_name) {
    std::wstring cmd = L"schtasks.exe /Delete /TN \"" + utf8_to_wide(task_name) + L"\" /F";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return false;
    }
    DWORD wait_res = WaitForSingleObject(pi.hProcess, 4000);
    DWORD code = 1;
    if (wait_res == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 1);
    } else {
        GetExitCodeProcess(pi.hProcess, &code);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

} // namespace

namespace {

std::vector<LeftoverItem> scan_leftovers_impl(
    const InstalledApp& app,
    bool include_uninstall_key,
    ScanProgress& progress,
    const std::vector<std::string>& other_install_dirs,
    size_t batch_idx,
    size_t batch_total,
    bool reset_found
) {
    auto report_frac = [&](float local_f) {
        progress.fraction.store(compute_batch_progress(batch_idx, batch_total, local_f));
    };

    report_frac(0.05f);
    if (reset_found) progress.found_count.store(0);

    std::vector<LeftoverItem> results;
    std::unordered_set<std::string> seen_paths;
    std::unordered_set<std::string> seen_regs;

    if (!app.install_location.empty()) {
        std::wstring wloc = utf8_to_wide(app.install_location);
        std::error_code ec;
        if (!is_protected_path(wloc) && !is_path_owned_by_other_app(app.install_location, other_install_dirs) && fs::exists(wloc, ec)) {
            LeftoverItem item;
            item.kind = fs::is_directory(wloc, ec) ? LeftoverKind::Directory : LeftoverKind::File;
            item.path = app.install_location;
            item.detail = "Install Directory";
            item.confidence = LeftoverConfidence::High;
            item.size_bytes = (item.kind == LeftoverKind::Directory)
                ? compute_directory_size(wloc, progress.cancel)
                : fs::file_size(wloc, ec);
            seen_paths.insert(to_lower_ascii(item.path));
            results.push_back(std::move(item));
            progress.found_count.fetch_add(1);
        }
    }
    report_frac(0.14f);

    const bool is_reg_hive = (app.hive == RegHive::HKLM_64 || app.hive == RegHive::HKLM_32 || app.hive == RegHive::HKCU);
    if (include_uninstall_key && !app.reg_subkey.empty() && is_reg_hive) {
        LeftoverItem reg_item;
        reg_item.kind = LeftoverKind::RegistryKey;
        reg_item.confidence = LeftoverConfidence::High;
        reg_item.path = "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" + app.reg_subkey;
        if (app.hive == RegHive::HKLM_64) {
            reg_item.reg_root = HKEY_LOCAL_MACHINE;
            reg_item.reg_view = KEY_WOW64_64KEY;
            reg_item.detail = "HKLM Uninstall Entry";
        } else if (app.hive == RegHive::HKLM_32) {
            reg_item.reg_root = HKEY_LOCAL_MACHINE;
            reg_item.reg_view = KEY_WOW64_32KEY;
            reg_item.detail = "HKLM (32-bit) Uninstall Entry";
        } else {
            reg_item.reg_root = HKEY_CURRENT_USER;
            reg_item.reg_view = 0;
            reg_item.detail = "HKCU Uninstall Entry";
        }
        seen_regs.insert(to_lower_ascii(reg_item.detail + "\\" + reg_item.path));
        results.push_back(std::move(reg_item));
        progress.found_count.fetch_add(1);
    }

    auto tokens = build_search_tokens(app);
    if (tokens.empty()) {
        report_frac(1.0f);
        return results;
    }

    struct FolderTarget {
        KNOWNFOLDERID id;
        const char* label;
        bool shortcuts_only;
        float progress_after;
    };

    const FolderTarget folders[] = {
        { FOLDERID_ProgramFiles,       "Program Files",        false, 0.24f },
        { FOLDERID_ProgramFilesX86,    "Program Files (x86)",  false, 0.34f },
        { FOLDERID_RoamingAppData,     "AppData\\Roaming",     false, 0.46f },
        { FOLDERID_LocalAppData,       "AppData\\Local",       false, 0.58f },
        { FOLDERID_LocalAppDataLow,    "AppData\\LocalLow",    false, 0.66f },
        { FOLDERID_ProgramData,        "ProgramData",          false, 0.74f },
        { FOLDERID_Programs,           "Start Menu (User)",    false, 0.80f },
        { FOLDERID_CommonPrograms,     "Start Menu (All)",     false, 0.84f },
        { FOLDERID_Desktop,            "Desktop",              true,  0.88f }
    };

    for (const auto& f : folders) {
        if (progress.cancel.load()) break;
        scan_directory_level(get_known_folder_w(f.id), tokens, f.label, f.shortcuts_only, other_install_dirs, results, seen_paths, progress);
        report_frac(f.progress_after);
    }

    scan_registry_software(HKEY_CURRENT_USER,  L"Software", KEY_WOW64_64KEY, "HKCU\\Software", tokens, results, seen_regs, progress);
    report_frac(0.93f);
    scan_registry_software(HKEY_LOCAL_MACHINE, L"SOFTWARE", KEY_WOW64_64KEY, "HKLM\\SOFTWARE", tokens, results, seen_regs, progress);
    report_frac(0.97f);
    scan_registry_software(HKEY_LOCAL_MACHINE, L"SOFTWARE", KEY_WOW64_32KEY, "HKLM\\SOFTWARE (32-bit)", tokens, results, seen_regs, progress);
    report_frac(0.98f);
    scan_services_leftovers(tokens, results, seen_regs, progress);
    scan_scheduled_tasks_leftovers(tokens, results, seen_paths, progress);

    report_frac(1.0f);
    return results;
}


} // namespace

std::vector<LeftoverItem> scan_leftovers(
    const InstalledApp& app,
    bool include_uninstall_key,
    ScanProgress& progress,
    const std::vector<std::string>& other_install_dirs
) {
    return scan_leftovers_impl(app, include_uninstall_key, progress, other_install_dirs, 0, 1, true);
}

std::vector<LeftoverItem> scan_leftovers_batch(
    const std::vector<InstalledApp>& apps,
    ScanProgress& progress,
    const std::vector<std::string>& other_install_dirs
) {
    progress.fraction.store(0.02f);
    progress.found_count.store(0);
    std::vector<LeftoverItem> combined;
    std::unordered_set<std::string> seen;

    if (apps.empty()) {
        progress.fraction.store(1.0f);
        return combined;
    }

    for (size_t i = 0; i < apps.size() && !progress.cancel.load(); ++i) {
        if (apps[i].hive == RegHive::StoreAppX) {
            progress.fraction.store(compute_batch_progress(i, apps.size(), 1.0f));
            continue;
        }
        auto items = scan_leftovers_impl(apps[i], false, progress, other_install_dirs, i, apps.size(), false);
        if (progress.cancel.load()) break;
        for (auto& it : items) {
            std::string key = std::to_string(static_cast<int>(it.kind)) + "|" + to_lower_ascii(it.path);
            if (seen.insert(key).second) {
                combined.push_back(std::move(it));
            }
        }
        progress.found_count.store(static_cast<int>(combined.size()));
    }
    progress.fraction.store(1.0f);
    return combined;
}

CleanReport delete_leftovers(const std::vector<LeftoverItem>& items, bool use_recycle_bin) {
    HRESULT com_hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool com_init = SUCCEEDED(com_hr);
    CleanReport report;

    for (const auto& item : items) {
        if (!item.selected) continue;

        if (item.kind == LeftoverKind::Service) {
            std::string reg_full = "HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Services\\" + item.path;
            std::string bkp = backup_registry_key_to_file(reg_full, "svc_" + item.path, false);
            if (!bkp.empty() && report.backup_reg_path.empty()) report.backup_reg_path = bkp;
            if (delete_windows_service(item.path)) {
                ++report.deleted_count;
            } else {
                ++report.failed_count;
                report.errors.push_back("Service delete failed (try Admin): " + item.path);
            }
        } else if (item.kind == LeftoverKind::ScheduledTask) {
            if (delete_scheduled_task(item.path)) {
                ++report.deleted_count;
            } else {
                ++report.failed_count;
                report.errors.push_back("Task delete failed (try Admin): " + item.path);
            }
        } else if (item.kind == LeftoverKind::RegistryKey) {
            if (!item.reg_root || item.path.empty()) {
                ++report.failed_count;
                report.errors.push_back("Invalid registry entry: " + item.path);
                continue;
            }
            std::string hive_str = (item.reg_root == HKEY_CURRENT_USER) ? "HKEY_CURRENT_USER" : "HKEY_LOCAL_MACHINE";
            std::string reg_full = hive_str + "\\" + item.path;
            bool is_wow32 = (item.reg_view == KEY_WOW64_32KEY);
            size_t leaf_pos = item.path.rfind('\\');
            std::string leaf_lbl = (leaf_pos != std::string::npos) ? item.path.substr(leaf_pos + 1) : "reg_backup";
            std::string bkp = backup_registry_key_to_file(reg_full, leaf_lbl, is_wow32);
            if (!bkp.empty() && report.backup_reg_path.empty()) report.backup_reg_path = bkp;

            std::wstring wsub = utf8_to_wide(item.path);
            HKEY parent = nullptr;
            size_t slash = wsub.rfind(L'\\');
            if (slash == std::wstring::npos) {
                ++report.failed_count;
                report.errors.push_back("Invalid registry path: " + item.path);
                continue;
            }
            std::wstring parent_path = wsub.substr(0, slash);
            std::wstring leaf = wsub.substr(slash + 1);

            LSTATUS st = RegOpenKeyExW(item.reg_root, parent_path.c_str(), 0, DELETE | KEY_ENUMERATE_SUB_KEYS | KEY_QUERY_VALUE | item.reg_view, &parent);
            if (st == ERROR_SUCCESS) {
                LSTATUS del_st = RegDeleteTreeW(parent, leaf.c_str());
                RegCloseKey(parent);
                if (del_st == ERROR_SUCCESS || del_st == ERROR_FILE_NOT_FOUND) {
                    ++report.deleted_count;
                } else {
                    ++report.failed_count;
                    report.errors.push_back("Registry delete failed (code " + std::to_string(del_st) + "): " + item.path);
                }
            } else if (st == ERROR_FILE_NOT_FOUND) {
                ++report.deleted_count;
            } else {
                ++report.failed_count;
                report.errors.push_back("Registry open failed (code " + std::to_string(st) + "): " + item.path);
            }
        } else {
            std::wstring wpath = utf8_to_wide(item.path);
            if (is_protected_path(wpath)) {
                ++report.failed_count;
                report.errors.push_back("Blocked protected path: " + item.path);
                continue;
            }
            if (delete_path_shell(wpath, use_recycle_bin)) {
                ++report.deleted_count;
                report.freed_bytes += item.size_bytes;
            } else {
                ++report.failed_count;
                report.failed_file_paths.push_back(item.path);
                report.errors.push_back("File delete failed (locked?): " + item.path);
            }
        }
    }

    if (com_init) CoUninitialize();
    return report;
}

} // namespace ub
