#include "power_tools.hpp"
#include "logic.hpp"
#include "registry_scanner.hpp"
#include "win_utils.hpp"
#include "settings.hpp"
#include "version.hpp"

#include <Windows.h>
#include <ObjIdl.h>
#include <ShObjIdl.h>
#include <ShlObj.h>
#include <shellapi.h>

#include <algorithm>
#include <future>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace fs = std::filesystem;

namespace ub {

namespace {

std::string now_ts() {
    std::time_t t = std::time(nullptr);
    std::tm tm_val{};
    localtime_s(&tm_val, &t);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
                  tm_val.tm_year + 1900, tm_val.tm_mon + 1, tm_val.tm_mday,
                  tm_val.tm_hour, tm_val.tm_min, tm_val.tm_sec);
    return buf;
}

std::string read_small_file(const fs::path& p, size_t max_bytes = 512 * 1024) {
    std::ifstream ifs{ p, std::ios::binary };
    if (!ifs.is_open()) return {};
    std::string data;
    data.resize(max_bytes);
    ifs.read(data.data(), static_cast<std::streamsize>(max_bytes));
    data.resize(static_cast<size_t>(ifs.gcount()));
    return data;
}

std::string resolve_chromium_msg(const fs::path& ver_dir, const std::string& raw_name) {
    if (raw_name.size() <= 8 || raw_name.rfind("__MSG_", 0) != 0 || !raw_name.ends_with("__")) {
        return raw_name;
    }
    std::string msg_key = raw_name.substr(6, raw_name.size() - 8);
    const wchar_t* locales[] = { L"en", L"en_US", L"en_GB" };
    for (const wchar_t* loc : locales) {
        fs::path msg_path = ver_dir / L"_locales" / loc / L"messages.json";
        std::error_code ec;
        if (!fs::exists(msg_path, ec)) continue;
        std::string txt = read_small_file(msg_path);
        if (txt.empty()) continue;

        // Case-insensitive search for "<msg_key>" block
        std::string low_txt = to_lower_ascii(txt);
        std::string low_pat = "\"" + to_lower_ascii(msg_key) + "\"";
        size_t pos = low_txt.find(low_pat);
        if (pos != std::string::npos) {
            std::string val = extract_json_string(txt, "message", pos);
            if (!val.empty()) return val;
        }
    }
    return raw_name;
}

void scan_chromium_browser(
    const fs::path& user_data_dir,
    const std::string& browser_name,
    std::vector<BrowserExtension>& out
) {
    std::error_code ec;
    if (!fs::exists(user_data_dir, ec) || !fs::is_directory(user_data_dir, ec)) return;

    for (const auto& prof_entry : fs::directory_iterator(user_data_dir, fs::directory_options::skip_permission_denied, ec)) {
        if (!prof_entry.is_directory(ec)) continue;
        std::string prof_name = wide_to_utf8(prof_entry.path().filename().wstring());
        if (prof_name != "Default" && prof_name.rfind("Profile ", 0) != 0) continue;

        fs::path ext_root = prof_entry.path() / L"Extensions";
        if (!fs::exists(ext_root, ec) || !fs::is_directory(ext_root, ec)) continue;

        for (const auto& ext_entry : fs::directory_iterator(ext_root, fs::directory_options::skip_permission_denied, ec)) {
            if (!ext_entry.is_directory(ec)) continue;
            std::string ext_id = wide_to_utf8(ext_entry.path().filename().wstring());
            if (ext_id == "Temp") continue;

            // Pick latest version folder inside Extensions/<ext_id>/
            fs::path best_ver;
            for (const auto& ver_entry : fs::directory_iterator(ext_entry.path(), fs::directory_options::skip_permission_denied, ec)) {
                if (!ver_entry.is_directory(ec)) continue;
                if (fs::exists(ver_entry.path() / L"manifest.json", ec)) {
                    best_ver = ver_entry.path();
                }
            }
            if (best_ver.empty()) continue;

            std::string manifest = read_small_file(best_ver / L"manifest.json", 128 * 1024);
            if (manifest.empty()) continue;

            std::string name = resolve_chromium_msg(best_ver, extract_json_string(manifest, "name"));
            std::string version = extract_json_string(manifest, "version");
            if (name.empty()) name = ext_id;

            BrowserExtension b;
            b.id = ext_id;
            b.browser = browser_name;
            b.profile = prof_name;
            b.name = name;
            b.version = version;
            b.path = wide_to_utf8(ext_entry.path().wstring());
            b.is_directory = true;
            out.push_back(std::move(b));
        }
    }
}

void scan_firefox_extensions(std::vector<BrowserExtension>& out) {
    std::wstring roaming = get_known_folder_w(FOLDERID_RoamingAppData);
    if (roaming.empty()) return;
    fs::path profiles_dir = fs::path(roaming) / L"Mozilla" / L"Firefox" / L"Profiles";
    std::error_code ec;
    if (!fs::exists(profiles_dir, ec) || !fs::is_directory(profiles_dir, ec)) return;

    for (const auto& prof : fs::directory_iterator(profiles_dir, fs::directory_options::skip_permission_denied, ec)) {
        if (!prof.is_directory(ec)) continue;
        fs::path ext_json = prof.path() / L"extensions.json";
        if (!fs::exists(ext_json, ec)) continue;

        std::string txt = read_small_file(ext_json, 2 * 1024 * 1024);
        if (txt.empty()) continue;
        std::string prof_name = wide_to_utf8(prof.path().filename().wstring());

        size_t pos = 0;
        while (true) {
            size_t next = 0;
            std::string loc = extract_json_string(txt, "location", pos, &next);
            if (loc.empty()) break;
            pos = next;
            if (loc != "app-profile") continue;

            size_t window_start = (pos > 600) ? (pos - 600) : 0;
            std::string id = extract_json_string(txt, "id", window_start);
            std::string ver = extract_json_string(txt, "version", window_start);
            std::string name = extract_json_string(txt, "name", pos);
            std::string xpi_path = extract_json_string(txt, "path", window_start);
            if (id.empty() || xpi_path.empty()) continue;

            // Unescape double backslashes in JSON path
            std::string clean_path;
            for (size_t i = 0; i < xpi_path.size(); ++i) {
                if (xpi_path[i] == '\\' && i + 1 < xpi_path.size() && xpi_path[i + 1] == '\\') {
                    clean_path.push_back('\\');
                    ++i;
                } else {
                    clean_path.push_back(xpi_path[i]);
                }
            }

            BrowserExtension b;
            b.id = id;
            b.browser = "Firefox";
            b.profile = prof_name;
            b.name = name.empty() ? id : name;
            b.version = ver;
            b.path = clean_path;
            b.is_directory = fs::is_directory(fs::path(utf8_to_wide(clean_path)), ec);
            out.push_back(std::move(b));
        }
    }
}

void snap_dir_level(const fs::path& root, SystemSnapshot& snap) {
    std::error_code ec;
    if (root.empty() || !fs::exists(root, ec) || !fs::is_directory(root, ec)) return;
    for (const auto& e : fs::directory_iterator(root, fs::directory_options::skip_permission_denied, ec)) {
        DWORD attr = GetFileAttributesW(e.path().c_str());
        if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        std::string full = wide_to_utf8(e.path().wstring());
        std::string low = to_lower_ascii(full);
        if (snap.fs_entries.insert(low).second) {
            snap.fs_display.emplace_back(std::move(full), e.is_directory(ec));
        }
    }
}

void snap_reg_level(HKEY root, const wchar_t* base_subkey, REGSAM view, const std::string& tag, SystemSnapshot& snap) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, base_subkey, 0, KEY_READ | view, &key) != ERROR_SUCCESS) return;

    DWORD count = 0, max_len = 0;
    if (RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, &count, &max_len,
                         nullptr, nullptr, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS) {
        if (count > 8192) count = 8192;
        std::wstring buf(max_len + 2, L'\0');
        std::string base_utf8 = wide_to_utf8(base_subkey);
        for (DWORD i = 0; i < count; ++i) {
            DWORD len = static_cast<DWORD>(buf.size());
            if (RegEnumKeyExW(key, i, buf.data(), &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) continue;
            std::string sub = wide_to_utf8(std::wstring(buf.data(), len));
            std::string full_sub = base_utf8 + "\\" + sub;
            std::string key_id = to_lower_ascii(tag + "|" + full_sub);
            if (snap.reg_entries.insert(key_id).second) {
                LeftoverItem li;
                li.kind = LeftoverKind::RegistryKey;
                li.confidence = LeftoverConfidence::High;
                li.path = full_sub;
                li.detail = tag;
                li.reg_root = root;
                li.reg_view = view;
                li.selected = true;
                snap.reg_items.push_back(std::move(li));
            }
        }
    }
    RegCloseKey(key);
}

bool run_command_capture_stdout(const std::wstring& cmd_in, std::string& out_text, DWORD timeout_ms = 25000) {
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE h_read = nullptr, h_write = nullptr;
    if (!CreatePipe(&h_read, &h_write, &sa, 0)) return false;
    SetHandleInformation(h_read, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = h_write;
    si.hStdError = h_write;

    PROCESS_INFORMATION pi{};
    std::wstring cmd = cmd_in;
    BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(h_write);

    if (!ok) {
        CloseHandle(h_read);
        return false;
    }

    out_text.clear();
    char buf[4096];
    DWORD read = 0;
    ULONGLONG start_tick = GetTickCount64();
    bool timed_out = false;

    while (true) {
        DWORD avail = 0;
        if (PeekNamedPipe(h_read, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
            if (ReadFile(h_read, buf, sizeof(buf), &read, nullptr) && read > 0) {
                out_text.append(buf, read);
                if (out_text.size() > 4 * 1024 * 1024) break;
            }
        } else {
            if (WaitForSingleObject(pi.hProcess, 40) == WAIT_OBJECT_0) {
                while (PeekNamedPipe(h_read, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
                    if (ReadFile(h_read, buf, sizeof(buf), &read, nullptr) && read > 0) {
                        out_text.append(buf, read);
                    } else break;
                }
                break;
            }
            if (GetTickCount64() - start_tick > timeout_ms) {
                timed_out = true;
                TerminateProcess(pi.hProcess, 1);
                WaitForSingleObject(pi.hProcess, 2000);
                break;
            }
        }
    }

    CloseHandle(h_read);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return !timed_out;
}

} // namespace

int queue_delete_on_reboot(const std::vector<std::string>& paths) {
    int queued = 0;
    std::error_code ec;

    for (const std::string& p_utf8 : paths) {
        std::wstring wp = utf8_to_wide(p_utf8);
        if (wp.size() <= 5) continue;
        fs::path root(wp);
        if (!fs::exists(root, ec)) continue;

        if (fs::is_directory(root, ec)) {
            std::vector<fs::path> dirs;
            std::vector<fs::path> files;
            dirs.push_back(root);

            fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
            fs::recursive_directory_iterator end;
            for (; !ec && it != end; it.increment(ec)) {
                DWORD attr = GetFileAttributesW(it->path().c_str());
                if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_REPARSE_POINT)) {
                    it.disable_recursion_pending();
                    continue;
                }
                if (it->is_directory(ec)) dirs.push_back(it->path());
                else files.push_back(it->path());
            }

            for (const auto& f : files) {
                if (MoveFileExW(f.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT)) ++queued;
            }
            for (auto dit = dirs.rbegin(); dit != dirs.rend(); ++dit) {
                if (MoveFileExW(dit->c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT)) ++queued;
            }
        } else {
            if (MoveFileExW(root.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT)) ++queued;
        }
    }
    return queued;
}

std::vector<BrowserExtension> scan_browser_extensions() {
    std::vector<BrowserExtension> out;
    std::wstring local = get_known_folder_w(FOLDERID_LocalAppData);
    std::wstring roaming = get_known_folder_w(FOLDERID_RoamingAppData);

    if (!local.empty()) {
        fs::path loc(local);
        scan_chromium_browser(loc / L"BraveSoftware" / L"Brave-Browser" / L"User Data", "Brave", out);
        scan_chromium_browser(loc / L"Google" / L"Chrome" / L"User Data", "Chrome", out);
        scan_chromium_browser(loc / L"Microsoft" / L"Edge" / L"User Data", "Edge", out);
        scan_chromium_browser(loc / L"Vivaldi" / L"User Data", "Vivaldi", out);
    }
    if (!roaming.empty()) {
        fs::path roam(roaming);
        scan_chromium_browser(roam / L"Opera Software" / L"Opera Stable", "Opera", out);
    }
    scan_firefox_extensions(out);

    std::sort(out.begin(), out.end(), [](const BrowserExtension& a, const BrowserExtension& b) {
        int c = _stricmp(a.browser.c_str(), b.browser.c_str());
        if (c != 0) return c < 0;
        return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
    });
    return out;
}

bool remove_browser_extension(const BrowserExtension& ext, bool use_recycle_bin) {
    if (ext.path.empty()) return false;
    return delete_path_shell(utf8_to_wide(ext.path), use_recycle_bin);
}

SystemSnapshot capture_system_snapshot() {
    SystemSnapshot snap;
    snap.valid = true;
    snap.timestamp = now_ts();

    const KNOWNFOLDERID dirs[] = {
        FOLDERID_ProgramFiles,
        FOLDERID_ProgramFilesX86,
        FOLDERID_LocalAppData,
        FOLDERID_RoamingAppData,
        FOLDERID_ProgramData,
        FOLDERID_Desktop,
        FOLDERID_Programs,
        FOLDERID_CommonPrograms
    };
    for (const auto& id : dirs) {
        snap_dir_level(get_known_folder_w(id), snap);
    }

    constexpr const wchar_t* kUninst = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall";
    snap_reg_level(HKEY_LOCAL_MACHINE, kUninst, KEY_WOW64_64KEY, "HKLM\\Uninstall (64)", snap);
    snap_reg_level(HKEY_LOCAL_MACHINE, kUninst, KEY_WOW64_32KEY, "HKLM\\Uninstall (32)", snap);
    snap_reg_level(HKEY_CURRENT_USER,  kUninst, 0,               "HKCU\\Uninstall",      snap);
    snap_reg_level(HKEY_CURRENT_USER,  L"Software", KEY_WOW64_64KEY, "HKCU\\Software",   snap);
    snap_reg_level(HKEY_LOCAL_MACHINE, L"SOFTWARE", KEY_WOW64_64KEY, "HKLM\\SOFTWARE",   snap);
    snap_reg_level(HKEY_LOCAL_MACHINE, L"SOFTWARE", KEY_WOW64_32KEY, "HKLM\\SOFTWARE (32)", snap);

    return snap;
}

std::vector<LeftoverItem> diff_system_snapshots(const SystemSnapshot& before, const SystemSnapshot& after) {
    std::vector<LeftoverItem> diff;
    if (!before.valid || !after.valid) return diff;

    std::error_code ec;
    for (const auto& [orig_path, is_dir] : after.fs_display) {
        std::string low = to_lower_ascii(orig_path);
        if (!before.fs_entries.contains(low)) {
            LeftoverItem item;
            item.kind = is_dir ? LeftoverKind::Directory : LeftoverKind::File;
            item.confidence = LeftoverConfidence::High;
            item.path = orig_path;
            item.detail = "Added since snapshot";
            item.selected = true;
            if (!is_dir) {
                item.size_bytes = fs::file_size(fs::path(utf8_to_wide(orig_path)), ec);
            }
            diff.push_back(std::move(item));
        }
    }

    for (const auto& ri : after.reg_items) {
        std::string key_id = to_lower_ascii(ri.detail + "|" + ri.path);
        if (!before.reg_entries.contains(key_id)) {
            diff.push_back(ri);
        }
    }

    return diff;
}

WingetCheckResult check_winget_updates() {
    WingetCheckResult res;
    std::string raw;
    if (!run_command_capture_stdout(L"winget.exe upgrade --accept-source-agreements --disable-interactivity", raw, 30000)) {
        res.error = "WinGet is not installed or unavailable.";
        return res;
    }
    res.upgrades = parse_winget_upgrade_output(raw);
    return res;
}

bool launch_winget_uninstall(const InstalledApp& app, HANDLE* out_process) {
    const bool has_id = !app.winget_id.empty();
    const std::string& target = has_id ? app.winget_id : app.name;
    if (target.empty()) return false;
    std::wstring cmd = L"winget.exe " + utf8_to_wide(build_winget_uninstall_args(target, has_id, true));

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        return false;
    }
    CloseHandle(pi.hThread);
    if (out_process) *out_process = pi.hProcess;
    else CloseHandle(pi.hProcess);
    return true;
}

bool launch_winget_upgrade(const std::string& winget_id, HANDLE* out_process) {
    if (winget_id.empty()) return false;
    std::wstring cmd = L"winget.exe upgrade --id \"" + utf8_to_wide(winget_id) + L"\" --exact --silent --accept-package-agreements --accept-source-agreements";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        return false;
    }
    CloseHandle(pi.hThread);
    if (out_process) *out_process = pi.hProcess;
    else CloseHandle(pi.hProcess);
    return true;
}

HunterTarget resolve_dropped_path(const std::wstring& dropped_path) {
    HunterTarget out;
    if (dropped_path.empty()) return out;

    std::wstring target = dropped_path;
    fs::path p(target);
    std::string ext = to_lower_ascii(wide_to_utf8(p.extension().wstring()));

    if (ext == ".lnk") {
        IShellLinkW* sl = nullptr;
        IPersistFile* pf = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void**>(&sl))) && sl) {
            if (SUCCEEDED(sl->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&pf))) && pf) {
                if (SUCCEEDED(pf->Load(target.c_str(), STGM_READ))) {
                    wchar_t resolved[MAX_PATH]{};
                    WIN32_FIND_DATAW wfd{};
                    if (SUCCEEDED(sl->GetPath(resolved, MAX_PATH, &wfd, 0)) && resolved[0] != L'\0') {
                        target = resolved;
                    }
                }
                pf->Release();
            }
            sl->Release();
        }
    }

    std::error_code ec;
    fs::path final_p(target);
    if (!fs::exists(final_p, ec)) return out;

    out.valid = true;
    if (fs::is_directory(final_p, ec)) {
        out.install_dir = wide_to_utf8(final_p.wstring());
        out.exe_name = wide_to_utf8(final_p.filename().wstring());
        out.window_title = out.exe_name;
    } else {
        out.exe_path = wide_to_utf8(final_p.wstring());
        out.exe_name = wide_to_utf8(final_p.filename().wstring());
        out.window_title = wide_to_utf8(final_p.stem().wstring());
        out.install_dir = wide_to_utf8(final_p.parent_path().wstring());
    }
    return out;
}

bool try_run_cli(int& out_exit_code) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv || argc <= 1) {
        if (argv) LocalFree(argv);
        return false;
    }

    bool flag_help = false;
    bool flag_list = false;
    bool flag_json = false;
    std::wstring export_path;

    for (int i = 1; i < argc; ++i) {
        std::string arg = to_lower_ascii(wide_to_utf8(argv[i]));
        if (arg == "--help" || arg == "-h") flag_help = true;
        else if (arg == "--list") flag_list = true;
        else if (arg == "--json") flag_json = true;
        else if (arg == "--export" && i + 1 < argc) {
            export_path = argv[++i];
        }
    }
    LocalFree(argv);

    if (!flag_help && !flag_list && !flag_json && export_path.empty()) {
        return false;
    }

    DWORD out_type = GetFileType(GetStdHandle(STD_OUTPUT_HANDLE));
    DWORD err_type = GetFileType(GetStdHandle(STD_ERROR_HANDLE));
    if ((out_type == FILE_TYPE_UNKNOWN || err_type == FILE_TYPE_UNKNOWN) && AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE* fp = nullptr;
        if (out_type == FILE_TYPE_UNKNOWN) freopen_s(&fp, "CONOUT$", "w", stdout);
        if (err_type == FILE_TYPE_UNKNOWN) freopen_s(&fp, "CONOUT$", "w", stderr);
    }

    if (flag_help) {
        std::cout << "UninstallBai v" << kAppVersion << " CLI\n"
                  << "  --list            Print installed apps to stdout\n"
                  << "  --json            Format output as JSON\n"
                  << "  --export <path>   Export inventory to JSON (.json) or CSV (.csv)\n";
        out_exit_code = 0;
        return true;
    }

    AppSettings settings = load_settings();
    auto apps = scan_installed_apps(settings.custom_portable_dirs);

    if (!export_path.empty()) {
        std::string exp_utf8 = wide_to_utf8(export_path);
        bool ok = false;
        if (to_lower_ascii(exp_utf8).ends_with(".json")) {
            ok = export_apps_json(apps, exp_utf8);
        } else {
            ok = export_apps_csv_to_path(apps, exp_utf8);
        }
        std::cout << (ok ? "Exported " : "Failed to export ") << apps.size() << " apps to " << exp_utf8 << "\n";
        out_exit_code = ok ? 0 : 1;
        return true;
    }

    if (flag_json) {
        std::cout << format_apps_json(apps) << "\n";
    } else {
        for (const auto& a : apps) {
            std::cout << a.name << "\t" << a.version << "\t" << a.hive_label() << "\t"
                      << format_size_kb(a.estimated_size_kb) << "\t" << a.install_location << "\n";
        }
    }

    out_exit_code = 0;
    return true;
}


FeaturesScanResult scan_windows_features_and_appx() {
    FeaturesScanResult res;

    // Run PowerShell Provisioned AppX query concurrently with DISM to halve load latency
    auto appx_future = std::async(std::launch::async, []() {
        std::string ps_out;
        std::wstring ps_cmd =
            L"powershell.exe -NoProfile -ExecutionPolicy Bypass -Command \""
            L"Get-AppxProvisionedPackage -Online | ForEach-Object { "
            L"$_.DisplayName + [char]9 + $_.PackageName + [char]9 + $_.Version }\"";
        if (run_command_capture_stdout(ps_cmd, ps_out, 25000)) {
            return parse_provisioned_appx_output(ps_out);
        }
        return std::vector<ProvisionedAppxInfo>{};
    });

    std::string dism_out;
    if (run_command_capture_stdout(L"dism.exe /Online /Get-Features /Format:Table", dism_out, 30000)) {
        res.features = parse_dism_features_output(dism_out);
        if (res.features.empty() && icontains(dism_out, "elevated")) {
            res.error = "Run UninstallBai as Admin to query Windows Optional Features.";
        }
    } else {
        res.error = "DISM failed (Admin privileges required).";
    }

    res.provisioned_appx = appx_future.get();
    return res;
}

bool set_windows_feature_enabled(const std::string& feature_name, bool enable, std::string& out_error) {
    if (!is_safe_feature_name(feature_name)) {
        out_error = "Invalid Windows feature name.";
        return false;
    }
    std::wstring cmd = enable
        ? (L"dism.exe /Online /Enable-Feature /FeatureName:" + utf8_to_wide(feature_name) + L" /All /NoRestart")
        : (L"dism.exe /Online /Disable-Feature /FeatureName:" + utf8_to_wide(feature_name) + L" /NoRestart");

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        out_error = "Failed to launch DISM (run as Admin).";
        return false;
    }
    WaitForSingleObject(pi.hProcess, 60000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (code == 0 || code == 3010) {
        if (code == 3010) out_error = "Feature updated (reboot required to complete).";
        return true;
    }
    out_error = "DISM exited with code " + std::to_string(code) + " (try Admin).";
    return false;
}

bool remove_provisioned_appx(const std::string& package_name, std::string& out_error) {
    if (package_name.empty()) return false;
    std::string escaped = escape_powershell_single_quoted(package_name);
    std::wstring cmd = L"powershell.exe -NoProfile -ExecutionPolicy Bypass -Command \""
                       L"Remove-AppxProvisionedPackage -Online -PackageName '" + utf8_to_wide(escaped) + L"'\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        out_error = "Failed to launch PowerShell.";
        return false;
    }
    WaitForSingleObject(pi.hProcess, 30000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (code == 0) return true;
    out_error = "Remove-AppxProvisionedPackage failed (run as Admin).";
    return false;
}

RealtimeInstallTracer::~RealtimeInstallTracer() {
    stop();
}

bool RealtimeInstallTracer::start() {
    stop();

    stop_event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stop_event_) return false;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        seen_.clear();
        pending_.clear();
    }

    running_.store(true, std::memory_order_release);

    struct WatchDir { KNOWNFOLDERID id; const char* label; };
    const WatchDir dirs[] = {
        { FOLDERID_ProgramFiles,    "Live: Program Files" },
        { FOLDERID_ProgramFilesX86, "Live: Program Files (x86)" },
        { FOLDERID_LocalAppData,    "Live: AppData\\Local" },
        { FOLDERID_RoamingAppData,  "Live: AppData\\Roaming" },
        { FOLDERID_ProgramData,     "Live: ProgramData" }
    };

    for (const auto& d : dirs) {
        std::wstring p = get_known_folder_w(d.id);
        if (!p.empty()) {
            threads_.emplace_back(&RealtimeInstallTracer::watch_dir_loop, this, std::move(p), std::string(d.label));
        }
    }

    threads_.emplace_back(&RealtimeInstallTracer::watch_reg_loop, this, HKEY_CURRENT_USER,  L"Software", KEY_WOW64_64KEY, std::string("Live: HKCU\\Software"));
    threads_.emplace_back(&RealtimeInstallTracer::watch_reg_loop, this, HKEY_LOCAL_MACHINE, L"SOFTWARE", KEY_WOW64_64KEY, std::string("Live: HKLM\\SOFTWARE"));
    return true;
}

void RealtimeInstallTracer::stop() {
    running_.store(false, std::memory_order_release);
    if (stop_event_) {
        SetEvent(stop_event_);
    }
    for (auto& t : threads_) {
        if (t.joinable()) t.join();
    }
    threads_.clear();
    if (stop_event_) {
        CloseHandle(stop_event_);
        stop_event_ = nullptr;
    }
}

bool RealtimeInstallTracer::poll_new_items(std::vector<LeftoverItem>& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (pending_.empty()) return false;
    out.insert(out.end(), std::make_move_iterator(pending_.begin()), std::make_move_iterator(pending_.end()));
    pending_.clear();
    return true;
}

void RealtimeInstallTracer::watch_dir_loop(std::wstring root_dir, std::string label) {
    HANDLE dir_h = CreateFileW(
        root_dir.c_str(),
        FILE_LIST_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
        nullptr
    );
    if (dir_h == INVALID_HANDLE_VALUE) return;

    HANDLE io_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!io_event) {
        CloseHandle(dir_h);
        return;
    }

    std::vector<BYTE> buf(32768);
    HANDLE wait_handles[2] = { stop_event_, io_event };

    while (running_.load(std::memory_order_acquire)) {
        ResetEvent(io_event);
        OVERLAPPED ov{};
        ov.hEvent = io_event;

        DWORD bytes = 0;
        BOOL ok = ReadDirectoryChangesW(
            dir_h, buf.data(), static_cast<DWORD>(buf.size()),
            FALSE,
            FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_FILE_NAME,
            &bytes, &ov, nullptr
        );
        if (!ok) break;

        DWORD wait = WaitForMultipleObjects(2, wait_handles, FALSE, INFINITE);
        if (wait == WAIT_OBJECT_0) {
            CancelIoEx(dir_h, &ov);
            DWORD dummy = 0;
            GetOverlappedResult(dir_h, &ov, &dummy, TRUE);
            break;
        }
        if (wait != WAIT_OBJECT_0 + 1) break;

        DWORD transferred = 0;
        if (!GetOverlappedResult(dir_h, &ov, &transferred, FALSE) || transferred == 0) continue;

        const BYTE* ptr = buf.data();
        while (true) {
            const auto* fni = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(ptr);
            if (fni->Action == FILE_ACTION_ADDED || fni->Action == FILE_ACTION_RENAMED_NEW_NAME) {
                std::wstring rel(fni->FileName, fni->FileNameLength / sizeof(wchar_t));
                std::wstring full_w = root_dir + L"\\" + rel;
                std::string full_utf8 = wide_to_utf8(full_w);
                if (!is_protected_path_utf8(full_utf8)) {
                    std::string key = "fs|" + to_lower_ascii(full_utf8);
                    std::lock_guard<std::mutex> lock(mutex_);
                    if (seen_.insert(key).second) {
                        DWORD attr = GetFileAttributesW(full_w.c_str());
                        LeftoverItem item;
                        item.kind = (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY))
                            ? LeftoverKind::Directory
                            : LeftoverKind::File;
                        item.confidence = LeftoverConfidence::High;
                        item.path = std::move(full_utf8);
                        item.detail = label;
                        item.selected = true;
                        pending_.push_back(std::move(item));
                    }
                }
            }
            if (fni->NextEntryOffset == 0) break;
            ptr += fni->NextEntryOffset;
        }
    }

    CloseHandle(io_event);
    CloseHandle(dir_h);
}

void RealtimeInstallTracer::watch_reg_loop(HKEY root, std::wstring subkey, REGSAM view, std::string label) {
    HKEY hkey = nullptr;
    if (RegOpenKeyExW(root, subkey.c_str(), 0, KEY_READ | KEY_NOTIFY | view, &hkey) != ERROR_SUCCESS) {
        return;
    }

    auto collect_subkeys = [&](std::unordered_set<std::string>& out_set) {
        DWORD count = 0, max_len = 0;
        if (RegQueryInfoKeyW(hkey, nullptr, nullptr, nullptr, &count, &max_len,
                             nullptr, nullptr, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) return;
        if (count > 8192) count = 8192;
        std::wstring buf(max_len + 2, L'\0');
        for (DWORD i = 0; i < count; ++i) {
            DWORD len = static_cast<DWORD>(buf.size());
            if (RegEnumKeyExW(hkey, i, buf.data(), &len, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS) {
                out_set.insert(wide_to_utf8(std::wstring(buf.data(), len)));
            }
        }
    };

    std::unordered_set<std::string> baseline;
    collect_subkeys(baseline);

    HANDLE reg_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!reg_event) {
        RegCloseKey(hkey);
        return;
    }

    HANDLE wait_handles[2] = { stop_event_, reg_event };
    std::string base_utf8 = wide_to_utf8(subkey);

    while (running_.load(std::memory_order_acquire)) {
        ResetEvent(reg_event);
        if (RegNotifyChangeKeyValue(hkey, FALSE, REG_NOTIFY_CHANGE_NAME, reg_event, TRUE) != ERROR_SUCCESS) {
            break;
        }
        DWORD wait = WaitForMultipleObjects(2, wait_handles, FALSE, INFINITE);
        if (wait == WAIT_OBJECT_0) break;
        if (wait != WAIT_OBJECT_0 + 1) break;

        std::unordered_set<std::string> current;
        collect_subkeys(current);
        for (const auto& name : current) {
            if (!baseline.contains(name)) {
                baseline.insert(name);
                std::string full_sub = base_utf8 + "\\" + name;
                std::string key = "reg|" + to_lower_ascii(label + "\\" + full_sub);
                std::lock_guard<std::mutex> lock(mutex_);
                if (seen_.insert(key).second) {
                    LeftoverItem item;
                    item.kind = LeftoverKind::RegistryKey;
                    item.confidence = LeftoverConfidence::High;
                    item.path = std::move(full_sub);
                    item.detail = label;
                    item.reg_root = root;
                    item.reg_view = view;
                    item.selected = true;
                    pending_.push_back(std::move(item));
                }
            }
        }
    }

    CloseHandle(reg_event);
    RegCloseKey(hkey);
}

} // namespace ub
