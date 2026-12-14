#include "leftover_scanner.hpp"
#include "registry_scanner.hpp"
#include "settings.hpp"

#include <ShlObj.h>
#include <shellapi.h>
#include <algorithm>
#include <cctype>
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

bool is_blocked_token(const std::string& lower) {
    static const std::unordered_set<std::string> kBlocked = {
        "windows", "microsoft", "system", "system32", "syswow64", "program", "programs",
        "common", "files", "data", "appdata", "local", "roaming", "programdata",
        "software", "client", "server", "update", "updater", "setup", "install",
        "installer", "uninstall", "driver", "drivers", "runtime", "redistributable",
        "tool", "tools", "utility", "utilities", "application", "apps", "core",
        "service", "services", "helper", "launcher", "game", "games", "studio",
        "corporation", "corp", "inc", "llc", "ltd", "gmbh", "technologies", "group",
        "intel", "amd", "nvidia", "realtek", "google", "apple", "adobe", "valve", "steam"
    };
    return lower.size() < 4 || kBlocked.contains(lower);
}

bool is_protected_path(const std::wstring& wpath) {
    std::string lower = to_lower_ascii(wide_to_utf8(wpath));
    while (lower.size() > 3 && (lower.back() == '\\' || lower.back() == '/')) {
        lower.pop_back();
    }
    // Block drive roots (e.g. C:\ or C:) and very short paths
    if (lower.size() <= 5) return true;

    // Block exact top-level system and shared directories
    std::string tail = (lower.size() >= 2 && lower[1] == ':') ? lower.substr(2) : lower;
    static const std::unordered_set<std::string> kExactProtected = {
        "\\windows", "\\program files", "\\program files (x86)",
        "\\programdata", "\\users", "\\perflogs", "\\recovery"
    };
    if (kExactProtected.contains(tail)) {
        return true;
    }

    static const char* kProtectedSubstrings[] = {
        "\\windows\\", "\\system32", "\\syswow64", "\\winsxs",
        "\\program files\\common files", "\\program files (x86)\\common files",
        "\\programdata\\microsoft", "\\windowsapps"
    };
    for (const char* p : kProtectedSubstrings) {
        if (lower.find(p) != std::string::npos) {
            return true;
        }
    }
    return false;
}

std::vector<std::string> build_search_tokens(const InstalledApp& app) {
    std::vector<std::string> tokens;
    std::unordered_set<std::string> seen;

    auto add_token = [&](const std::string& raw) {
        std::string cleaned;
        for (char c : raw) {
            if (std::isalnum(static_cast<unsigned char>(c)) || c == ' ' || c == '-' || c == '_') {
                cleaned.push_back(c);
            }
        }
        while (!cleaned.empty() && cleaned.front() == ' ') cleaned.erase(cleaned.begin());
        while (!cleaned.empty() && cleaned.back() == ' ') cleaned.pop_back();

        std::string lower = to_lower_ascii(cleaned);
        if (!is_blocked_token(lower) && seen.insert(lower).second) {
            tokens.push_back(lower);
        }
    };

    std::string base_name = app.name;
    size_t paren = base_name.find('(');
    if (paren != std::string::npos && paren >= 4) {
        base_name = base_name.substr(0, paren);
    }
    add_token(base_name);

    if (!app.install_location.empty()) {
        fs::path p(utf8_to_wide(app.install_location));
        if (p.has_filename()) {
            add_token(wide_to_utf8(p.filename().wstring()));
        }
    }

    size_t sp = base_name.find(' ');
    if (sp != std::string::npos) {
        add_token(base_name.substr(0, sp));
    }

    return tokens;
}

int match_token_confidence(const std::string& candidate_name, const std::vector<std::string>& tokens) {
    std::string lower = to_lower_ascii(candidate_name);
    int best = 0;
    for (const std::string& tok : tokens) {
        if (lower == tok) return 2;
        if (tok.size() >= 6 && lower.find(tok) != std::string::npos) best = 1;
    }
    return best;
}

bool matches_any_token(const std::string& candidate_name, const std::vector<std::string>& tokens) {
    return match_token_confidence(candidate_name, tokens) > 0;
}

uint64_t compute_directory_size(const fs::path& dir, int max_files = 8000) {
    uint64_t total = 0;
    int visited = 0;
    std::error_code ec;

    fs::recursive_directory_iterator it(
        dir,
        fs::directory_options::skip_permission_denied,
        ec
    );
    fs::recursive_directory_iterator end;

    for (; !ec && it != end && visited < max_files; it.increment(ec)) {
        DWORD attr = GetFileAttributesW(it->path().c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_REPARSE_POINT)) {
            it.disable_recursion_pending();
            continue;
        }
        if (it->is_regular_file(ec)) {
            total += it->file_size(ec);
            ++visited;
        }
    }
    return total;
}

std::wstring get_known_folder(REFKNOWNFOLDERID id) {
    PWSTR raw = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &raw)) && raw) {
        std::wstring result(raw);
        CoTaskMemFree(raw);
        return result;
    }
    return {};
}

void scan_directory_level(
    const fs::path& root,
    const std::vector<std::string>& tokens,
    const std::string& label,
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

        std::string name = wide_to_utf8(entry.path().filename().wstring());
        int conf = match_token_confidence(name, tokens);
        if (conf == 0) continue;

        std::string full_path = wide_to_utf8(entry.path().wstring());
        std::string key = to_lower_ascii(full_path);
        if (!seen_paths.insert(key).second) continue;

        LeftoverItem item;
        item.confidence = (conf == 2) ? LeftoverConfidence::High : LeftoverConfidence::Medium;
        item.path = full_path;
        item.detail = label;
        if (entry.is_directory(ec)) {
            item.kind = LeftoverKind::Directory;
            item.size_bytes = compute_directory_size(entry.path());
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

    DWORD count = 0;
    DWORD max_len = 0;
    if (RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, &count, &max_len,
                         nullptr, nullptr, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS) {
        if (count > 8192) count = 8192;
        std::wstring buf(max_len + 2, L'\0');
        for (DWORD i = 0; i < count && !progress.cancel.load(); ++i) {
            DWORD len = static_cast<DWORD>(buf.size());
            if (RegEnumKeyExW(key, i, buf.data(), &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
                continue;
            }
            std::string sub_utf8 = wide_to_utf8(std::wstring(buf.data(), len));
            int conf = match_token_confidence(sub_utf8, tokens);
            if (conf == 0) continue;

            std::string full = hive_prefix + "\\" + sub_utf8;
            if (!seen_keys.insert(to_lower_ascii(full)).second) continue;

            LeftoverItem item;
            item.kind = LeftoverKind::RegistryKey;
            item.confidence = (conf == 2) ? LeftoverConfidence::High : LeftoverConfidence::Medium;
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
            if (!matches_any_token(svc_name, tokens)) continue;

            // Never flag core Windows/driver services in System32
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

            std::string id = "service\\" + to_lower_ascii(svc_name);
            if (!seen_regs.insert(id).second) continue;

            LeftoverItem item;
            item.kind = LeftoverKind::Service;
            item.confidence = LeftoverConfidence::Low;
            item.path = svc_name;
            item.detail = "Windows Service";
            item.reg_root = HKEY_LOCAL_MACHINE;
            item.reg_view = KEY_WOW64_64KEY;
            item.selected = false; // Unchecked by default for safety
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
    fs::path tasks_root = L"C:\\Windows\\System32\\Tasks";
    std::error_code ec;
    if (!fs::exists(tasks_root, ec) || !fs::is_directory(tasks_root, ec)) return;

    for (const auto& entry : fs::directory_iterator(tasks_root, fs::directory_options::skip_permission_denied, ec)) {
        if (progress.cancel.load()) break;
        std::string name = wide_to_utf8(entry.path().filename().wstring());
        if (to_lower_ascii(name) == "microsoft") continue;

        if (entry.is_regular_file(ec)) {
            if (!matches_any_token(name, tokens)) continue;
            std::string task_name = "\\" + name;
            if (!seen_paths.insert("task\\" + to_lower_ascii(task_name)).second) continue;

            LeftoverItem item;
            item.kind = LeftoverKind::ScheduledTask;
            item.confidence = LeftoverConfidence::Low;
            item.path = task_name;
            item.detail = "Scheduled Task";
            item.selected = false; // Unchecked by default for safety
            out.push_back(std::move(item));
            progress.found_count.fetch_add(1);
        } else if (entry.is_directory(ec) && matches_any_token(name, tokens)) {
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
    WaitForSingleObject(pi.hProcess, 4000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

bool delete_path_shell(std::wstring path, bool recycle) {
    while (path.size() > 3 && (path.back() == L'\\' || path.back() == L'/')) {
        path.pop_back();
    }
    for (wchar_t& c : path) {
        if (c == L'/') c = L'\\';
    }
    path.push_back(L'\0');

    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = path.c_str();
    op.fFlags = FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
    if (recycle) {
        op.fFlags |= FOF_ALLOWUNDO;
    }
    return SHFileOperationW(&op) == 0 && !op.fAnyOperationsAborted;
}

} // namespace

std::vector<LeftoverItem> scan_leftovers(
    const InstalledApp& app,
    bool include_uninstall_key,
    ScanProgress& progress
) {
    progress.fraction.store(0.05f);
    progress.found_count.store(0);

    std::vector<LeftoverItem> results;
    std::unordered_set<std::string> seen_paths;
    std::unordered_set<std::string> seen_regs;

    if (!app.install_location.empty()) {
        std::wstring wloc = utf8_to_wide(app.install_location);
        std::error_code ec;
        if (!is_protected_path(wloc) && fs::exists(wloc, ec)) {
            LeftoverItem item;
            item.kind = fs::is_directory(wloc, ec) ? LeftoverKind::Directory : LeftoverKind::File;
            item.path = app.install_location;
            item.detail = "Install Directory";
            item.confidence = LeftoverConfidence::High;
            item.size_bytes = (item.kind == LeftoverKind::Directory)
                ? compute_directory_size(wloc)
                : fs::file_size(wloc, ec);
            seen_paths.insert(to_lower_ascii(item.path));
            results.push_back(std::move(item));
            progress.found_count.fetch_add(1);
        }
    }
    progress.fraction.store(0.14f);

    if (include_uninstall_key && !app.reg_subkey.empty() && app.hive != RegHive::StoreAppX) {
        LeftoverItem reg_item;
        reg_item.kind = LeftoverKind::RegistryKey;
        reg_item.confidence = LeftoverConfidence::High;
        switch (app.hive) {
            case RegHive::HKLM_64:
                reg_item.reg_root = HKEY_LOCAL_MACHINE;
                reg_item.reg_view = KEY_WOW64_64KEY;
                reg_item.path = "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" + app.reg_subkey;
                reg_item.detail = "HKLM Uninstall Entry";
                break;
            case RegHive::HKLM_32:
                reg_item.reg_root = HKEY_LOCAL_MACHINE;
                reg_item.reg_view = KEY_WOW64_32KEY;
                reg_item.path = "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" + app.reg_subkey;
                reg_item.detail = "HKLM (32-bit) Uninstall Entry";
                break;
            case RegHive::HKCU:
                reg_item.reg_root = HKEY_CURRENT_USER;
                reg_item.reg_view = 0;
                reg_item.path = "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" + app.reg_subkey;
                reg_item.detail = "HKCU Uninstall Entry";
                break;
            default:
                break;
        }
        seen_regs.insert(to_lower_ascii(reg_item.detail + "\\" + reg_item.path));
        results.push_back(std::move(reg_item));
        progress.found_count.fetch_add(1);
    }

    auto tokens = build_search_tokens(app);
    if (tokens.empty()) {
        progress.fraction.store(1.0f);
        return results;
    }

    struct FolderTarget {
        KNOWNFOLDERID id;
        const char* label;
        float progress_after;
    };

    const FolderTarget folders[] = {
        { FOLDERID_ProgramFiles,       "Program Files",        0.24f },
        { FOLDERID_ProgramFilesX86,    "Program Files (x86)",  0.34f },
        { FOLDERID_RoamingAppData,     "AppData\\Roaming",     0.46f },
        { FOLDERID_LocalAppData,       "AppData\\Local",       0.58f },
        { FOLDERID_LocalAppDataLow,    "AppData\\LocalLow",    0.66f },
        { FOLDERID_ProgramData,        "ProgramData",          0.74f },
        { FOLDERID_Programs,           "Start Menu (User)",    0.80f },
        { FOLDERID_CommonPrograms,     "Start Menu (All)",     0.84f },
        { FOLDERID_Desktop,            "Desktop",              0.88f }
    };

    for (const auto& f : folders) {
        if (progress.cancel.load()) break;
        std::wstring base = get_known_folder(f.id);
        scan_directory_level(base, tokens, f.label, results, seen_paths, progress);
        progress.fraction.store(f.progress_after);
    }

    scan_registry_software(HKEY_CURRENT_USER,  L"Software", KEY_WOW64_64KEY, "HKCU\\Software", tokens, results, seen_regs, progress);
    progress.fraction.store(0.93f);
    scan_registry_software(HKEY_LOCAL_MACHINE, L"SOFTWARE", KEY_WOW64_64KEY, "HKLM\\SOFTWARE", tokens, results, seen_regs, progress);
    progress.fraction.store(0.97f);
    scan_registry_software(HKEY_LOCAL_MACHINE, L"SOFTWARE", KEY_WOW64_32KEY, "HKLM\\SOFTWARE (32-bit)", tokens, results, seen_regs, progress);
    progress.fraction.store(0.98f);
    scan_services_leftovers(tokens, results, seen_regs, progress);
    scan_scheduled_tasks_leftovers(tokens, results, seen_paths, progress);

    progress.fraction.store(1.0f);
    return results;
}

CleanReport delete_leftovers(const std::vector<LeftoverItem>& items, bool use_recycle_bin) {
    CleanReport report;

    for (const auto& item : items) {
        if (!item.selected) continue;

        if (item.kind == LeftoverKind::Service) {
            std::string reg_full = "HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Services\\" + item.path;
            std::string bkp = backup_registry_key_to_file(reg_full, "svc_" + item.path);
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
            std::string hive_str = (item.reg_root == HKEY_CURRENT_USER) ? "HKEY_CURRENT_USER" : "HKEY_LOCAL_MACHINE";
            std::string reg_full = hive_str + "\\" + item.path;
            std::string bkp = backup_registry_key_to_file(reg_full, "reg_backup");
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

    return report;
}

} // namespace sb
