#include "registry_scanner.hpp"

#include <ShlObj.h>
#include <shellapi.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <unordered_set>

namespace sb {

namespace {

struct ScopedRegKey {
    HKEY handle = nullptr;
    ScopedRegKey() = default;
    explicit ScopedRegKey(HKEY k) : handle(k) {}
    ~ScopedRegKey() {
        if (handle) {
            RegCloseKey(handle);
        }
    }
    ScopedRegKey(const ScopedRegKey&) = delete;
    ScopedRegKey& operator=(const ScopedRegKey&) = delete;
};

std::wstring expand_env_if_needed(const std::wstring& s) {
    if (s.find(L'%') == std::wstring::npos) {
        return s;
    }
    DWORD needed = ExpandEnvironmentStringsW(s.c_str(), nullptr, 0);
    if (needed > 1) {
        std::wstring expanded(needed, L'\0');
        if (ExpandEnvironmentStringsW(s.c_str(), expanded.data(), needed) > 0) {
            while (!expanded.empty() && expanded.back() == L'\0') {
                expanded.pop_back();
            }
            return expanded;
        }
    }
    return s;
}

std::wstring read_reg_string(HKEY key, const wchar_t* value_name) {
    DWORD type = 0;
    DWORD size = 0;
    if (RegQueryValueExW(key, value_name, nullptr, &type, nullptr, &size) != ERROR_SUCCESS) {
        return {};
    }
    if ((type != REG_SZ && type != REG_EXPAND_SZ) || size < sizeof(wchar_t)) {
        return {};
    }

    std::wstring buf(size / sizeof(wchar_t), L'\0');
    if (RegQueryValueExW(key, value_name, nullptr, &type, reinterpret_cast<LPBYTE>(buf.data()), &size) != ERROR_SUCCESS) {
        return {};
    }

    while (!buf.empty() && buf.back() == L'\0') {
        buf.pop_back();
    }

    if (type == REG_EXPAND_SZ && !buf.empty()) {
        return expand_env_if_needed(buf);
    }
    return buf;
}

DWORD read_reg_dword(HKEY key, const wchar_t* value_name, DWORD fallback = 0) {
    DWORD type = 0;
    DWORD value = fallback;
    DWORD size = sizeof(DWORD);
    if (RegQueryValueExW(key, value_name, nullptr, &type, reinterpret_cast<LPBYTE>(&value), &size) != ERROR_SUCCESS) {
        return fallback;
    }
    return (type == REG_DWORD) ? value : fallback;
}

std::string normalize_install_path(std::string p) {
    while (!p.empty() && (p.front() == '"' || p.front() == ' ')) {
        p.erase(p.begin());
    }
    while (!p.empty() && (p.back() == '"' || p.back() == ' ')) {
        p.pop_back();
    }
    while (p.size() > 3 && (p.back() == '\\' || p.back() == '/')) {
        p.pop_back();
    }
    return p;
}

void enumerate_hive(
    HKEY root,
    const wchar_t* subkey_path,
    REGSAM sam_flags,
    RegHive hive_tag,
    std::vector<InstalledApp>& out,
    std::unordered_set<std::string>& seen_keys
) {
    HKEY raw_root = nullptr;
    if (RegOpenKeyExW(root, subkey_path, 0, KEY_READ | sam_flags, &raw_root) != ERROR_SUCCESS) {
        return;
    }
    ScopedRegKey uninstall_root(raw_root);

    DWORD subkey_count = 0;
    DWORD max_subkey_len = 0;
    if (RegQueryInfoKeyW(
            uninstall_root.handle, nullptr, nullptr, nullptr,
            &subkey_count, &max_subkey_len,
            nullptr, nullptr, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
        return;
    }

    if (subkey_count > 16384) {
        subkey_count = 16384;
    }

    std::wstring name_buf(max_subkey_len + 2, L'\0');
    for (DWORD i = 0; i < subkey_count; ++i) {
        DWORD name_len = static_cast<DWORD>(name_buf.size());
        if (RegEnumKeyExW(uninstall_root.handle, i, name_buf.data(), &name_len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
            continue;
        }

        std::wstring subkey_name(name_buf.data(), name_len);
        HKEY raw_item = nullptr;
        if (RegOpenKeyExW(uninstall_root.handle, subkey_name.c_str(), 0, KEY_READ | sam_flags, &raw_item) != ERROR_SUCCESS) {
            continue;
        }
        ScopedRegKey item_key(raw_item);

        std::wstring display_name = read_reg_string(item_key.handle, L"DisplayName");
        if (display_name.empty()) {
            continue;
        }

        std::wstring uninstall_str = read_reg_string(item_key.handle, L"UninstallString");
        std::wstring quiet_uninstall = read_reg_string(item_key.handle, L"QuietUninstallString");
        std::wstring parent_key = read_reg_string(item_key.handle, L"ParentKeyName");

        bool sys_comp = read_reg_dword(item_key.handle, L"SystemComponent", 0) != 0;
        if (uninstall_str.empty() && quiet_uninstall.empty() && !sys_comp) {
            continue;
        }
        if (!parent_key.empty()) {
            sys_comp = true;
        }

        InstalledApp app;
        app.hive = hive_tag;
        app.reg_subkey = wide_to_utf8(subkey_name);
        app.id = app.full_reg_path();
        if (!seen_keys.insert(app.id).second) {
            continue;
        }

        app.name = wide_to_utf8(display_name);
        app.version = wide_to_utf8(read_reg_string(item_key.handle, L"DisplayVersion"));
        app.publisher = wide_to_utf8(read_reg_string(item_key.handle, L"Publisher"));
        app.install_date = wide_to_utf8(read_reg_string(item_key.handle, L"InstallDate"));

        std::wstring raw_loc = expand_env_if_needed(read_reg_string(item_key.handle, L"InstallLocation"));
        app.install_location = normalize_install_path(wide_to_utf8(raw_loc));
        app.uninstall_string = wide_to_utf8(uninstall_str);
        app.quiet_uninstall_string = wide_to_utf8(quiet_uninstall);
        app.display_icon = wide_to_utf8(read_reg_string(item_key.handle, L"DisplayIcon"));
        app.estimated_size_kb = read_reg_dword(item_key.handle, L"EstimatedSize", 0);
        app.is_system_component = sys_comp;
        app.is_windows_installer = read_reg_dword(item_key.handle, L"WindowsInstaller", 0) != 0;

        if (!app.install_location.empty()) {
            std::wstring wloc = utf8_to_wide(app.install_location);
            DWORD attr = GetFileAttributesW(wloc.c_str());
            app.is_orphan = (attr == INVALID_FILE_ATTRIBUTES);
        }

        out.push_back(std::move(app));
    }
}

void enumerate_store_apps(std::vector<InstalledApp>& out, std::unordered_set<std::string>& seen_keys) {
    constexpr const wchar_t* kAppxPath =
        L"Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\AppModel\\Repository\\Packages";

    HKEY raw_root = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kAppxPath, 0, KEY_READ, &raw_root) != ERROR_SUCCESS) {
        return;
    }
    ScopedRegKey root(raw_root);

    DWORD count = 0;
    DWORD max_len = 0;
    if (RegQueryInfoKeyW(root.handle, nullptr, nullptr, nullptr, &count, &max_len,
                         nullptr, nullptr, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
        return;
    }
    if (count > 4096) count = 4096;

    std::wstring buf(max_len + 2, L'\0');
    for (DWORD i = 0; i < count; ++i) {
        DWORD len = static_cast<DWORD>(buf.size());
        if (RegEnumKeyExW(root.handle, i, buf.data(), &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
            continue;
        }
        std::wstring pkg_full(buf.data(), len);
        HKEY raw_pkg = nullptr;
        if (RegOpenKeyExW(root.handle, pkg_full.c_str(), 0, KEY_READ, &raw_pkg) != ERROR_SUCCESS) {
            continue;
        }
        ScopedRegKey pkg_key(raw_pkg);

        std::wstring display = read_reg_string(pkg_key.handle, L"DisplayName");
        std::wstring root_folder = read_reg_string(pkg_key.handle, L"PackageRootFolder");
        if (display.empty() ||
            display.rfind(L"@{", 0) == 0 ||
            display.rfind(L"ms-resource:", 0) == 0) {
            size_t u = pkg_full.find(L'_');
            display = (u != std::wstring::npos) ? pkg_full.substr(0, u) : pkg_full;
        }

        std::string full_utf8 = wide_to_utf8(pkg_full);
        if (full_utf8.find("Microsoft.VCLibs") != std::string::npos ||
            full_utf8.find("Microsoft.NET.Native") != std::string::npos ||
            full_utf8.find("Microsoft.UI.Xaml") != std::string::npos ||
            full_utf8.find("Microsoft.WindowsAppRuntime") != std::string::npos) {
            continue;
        }

        InstalledApp app;
        app.hive = RegHive::StoreAppX;
        app.appx_package_full_name = full_utf8;
        app.id = "APPX\\" + full_utf8;
        if (!seen_keys.insert(app.id).second) {
            continue;
        }

        app.name = wide_to_utf8(display);
        app.publisher = "Microsoft Store / AppX";
        app.install_location = normalize_install_path(wide_to_utf8(root_folder));

        size_t u1 = full_utf8.find('_');
        if (u1 != std::string::npos) {
            size_t u2 = full_utf8.find('_', u1 + 1);
            if (u2 != std::string::npos && u2 > u1 + 1) {
                app.version = full_utf8.substr(u1 + 1, u2 - u1 - 1);
            }
        }

        out.push_back(std::move(app));
    }
}

std::string normalize_msi_command(std::string cmd, bool quiet) {
    std::string lower = cmd;
    for (char& c : lower) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    if (lower.find("msiexec") != std::string::npos) {
        size_t pos = lower.find("/i");
        if (pos == std::string::npos) pos = lower.find("-i");
        if (pos != std::string::npos) {
            cmd[pos + 1] = 'X';
        }
        if (quiet && lower.find("/q") == std::string::npos && lower.find("-q") == std::string::npos) {
            cmd += " /qn";
        }
    }
    return cmd;
}

void split_command_line(const std::wstring& cmd, std::wstring& exe_path, std::wstring& args) {
    exe_path.clear();
    args.clear();
    if (cmd.empty()) return;

    if (cmd.front() == L'"') {
        size_t end_q = cmd.find(L'"', 1);
        if (end_q != std::wstring::npos) {
            exe_path = cmd.substr(1, end_q - 1);
            if (end_q + 1 < cmd.size()) {
                args = cmd.substr(end_q + 1);
                while (!args.empty() && args.front() == L' ') args.erase(args.begin());
            }
            return;
        }
    }

    std::wstring lower = cmd;
    for (wchar_t& c : lower) {
        c = static_cast<wchar_t>(towlower(c));
    }
    size_t exe_pos = lower.find(L".exe");
    if (exe_pos != std::wstring::npos) {
        size_t split_at = exe_pos + 4;
        exe_path = cmd.substr(0, split_at);
        if (split_at < cmd.size()) {
            args = cmd.substr(split_at);
            while (!args.empty() && args.front() == L' ') args.erase(args.begin());
        }
        return;
    }

    size_t sp = cmd.find(L' ');
    if (sp != std::wstring::npos) {
        exe_path = cmd.substr(0, sp);
        args = cmd.substr(sp + 1);
    } else {
        exe_path = cmd;
    }
}


std::string to_lower_copy(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string unescape_vdf_path(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '\\' && i + 1 < raw.size() && raw[i + 1] == '\\') {
            out.push_back('\\');
            ++i;
        } else {
            out.push_back(raw[i]);
        }
    }
    return out;
}

std::string parse_vdf_value(const std::string& text, const std::string& key) {
    std::string pat = "\"" + key + "\"";
    size_t pos = 0;
    while (true) {
        pos = text.find(pat, pos);
        if (pos == std::string::npos) return {};
        size_t q1 = text.find('"', pos + pat.size());
        if (q1 == std::string::npos) return {};
        size_t q2 = text.find('"', q1 + 1);
        if (q2 == std::string::npos) return {};
        return text.substr(q1 + 1, q2 - q1 - 1);
    }
}

std::string parse_json_str_simple(const std::string& json, const std::string& key) {
    std::string pat = "\"" + key + "\"";
    size_t pos = json.find(pat);
    if (pos == std::string::npos) return {};
    pos = json.find(':', pos + pat.size());
    if (pos == std::string::npos) return {};
    pos = json.find('"', pos + 1);
    if (pos == std::string::npos) return {};
    ++pos;
    std::string out;
    bool esc = false;
    for (size_t i = pos; i < json.size(); ++i) {
        char c = json[i];
        if (esc) {
            out.push_back(c);
            esc = false;
        } else if (c == '\\') {
            esc = true;
        } else if (c == '"') {
            return out;
        } else {
            out.push_back(c);
        }
    }
    return {};
}

uint64_t parse_json_u64_simple(const std::string& json, const std::string& key) {
    std::string pat = "\"" + key + "\"";
    size_t pos = json.find(pat);
    if (pos == std::string::npos) return 0;
    pos = json.find(':', pos + pat.size());
    if (pos == std::string::npos) return 0;
    ++pos;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '"')) ++pos;
    return std::strtoull(json.c_str() + pos, nullptr, 10);
}

void enumerate_steam_and_epic_games(std::vector<InstalledApp>& out, std::unordered_set<std::string>& seen_keys) {
    namespace fs = std::filesystem;

    // Build lookup of already-known names & install dirs to avoid duplicates
    std::unordered_set<std::string> known_names;
    std::unordered_set<std::string> known_dirs;
    for (const auto& a : out) {
        known_names.insert(to_lower_copy(a.name));
        if (!a.install_location.empty()) {
            known_dirs.insert(to_lower_copy(a.install_location));
        }
    }

    // 1. Steam library folders
    std::vector<std::wstring> steam_libs;
    HKEY steam_key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", 0, KEY_READ, &steam_key) == ERROR_SUCCESS) {
        std::wstring steam_path = read_reg_string(steam_key, L"SteamPath");
        RegCloseKey(steam_key);
        if (!steam_path.empty()) {
            for (wchar_t& c : steam_path) if (c == L'/') c = L'\\';
            steam_libs.push_back(steam_path);

            fs::path vdf_path = fs::path(steam_path) / L"steamapps" / L"libraryfolders.vdf";
            std::ifstream ifs(vdf_path, std::ios::binary);
            if (ifs.is_open()) {
                std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
                size_t pos = 0;
                while (true) {
                    pos = content.find("\"path\"", pos);
                    if (pos == std::string::npos) break;
                    size_t q1 = content.find('"', pos + 6);
                    if (q1 == std::string::npos) break;
                    size_t q2 = content.find('"', q1 + 1);
                    if (q2 == std::string::npos) break;
                    std::string lib = unescape_vdf_path(content.substr(q1 + 1, q2 - q1 - 1));
                    pos = q2 + 1;
                    if (!lib.empty()) {
                        std::wstring wlib = utf8_to_wide(lib);
                        if (std::find(steam_libs.begin(), steam_libs.end(), wlib) == steam_libs.end()) {
                            steam_libs.push_back(std::move(wlib));
                        }
                    }
                }
            }
        }
    }

    for (const auto& lib : steam_libs) {
        fs::path steamapps = fs::path(lib) / L"steamapps";
        std::error_code ec;
        if (!fs::exists(steamapps, ec) || !fs::is_directory(steamapps, ec)) continue;

        for (const auto& entry : fs::directory_iterator(steamapps, fs::directory_options::skip_permission_denied, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            std::string fname = wide_to_utf8(entry.path().filename().wstring());
            if (fname.rfind("appmanifest_", 0) != 0 || !fname.ends_with(".acf")) continue;

            std::ifstream ifs(entry.path(), std::ios::binary);
            if (!ifs.is_open()) continue;
            std::string acf((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());

            std::string appid = parse_vdf_value(acf, "appid");
            std::string name = parse_vdf_value(acf, "name");
            std::string installdir = parse_vdf_value(acf, "installdir");
            std::string size_str = parse_vdf_value(acf, "SizeOnDisk");
            if (appid.empty() || name.empty()) continue;

            // Skip Steamworks Common Redistributables
            if (appid == "228980") continue;

            std::string full_dir = installdir.empty()
                ? ""
                : normalize_install_path(wide_to_utf8((steamapps / L"common" / utf8_to_wide(installdir)).wstring()));

            if (known_names.contains(to_lower_copy(name)) ||
                (!full_dir.empty() && known_dirs.contains(to_lower_copy(full_dir)))) {
                continue;
            }

            InstalledApp app;
            app.hive = RegHive::GameLauncher;
            app.reg_subkey = "Steam\\" + appid;
            app.id = "GAME\\Steam\\" + appid;
            if (!seen_keys.insert(app.id).second) continue;

            app.name = name;
            app.publisher = "Steam";
            app.install_location = full_dir;
            app.uninstall_string = "steam://uninstall/" + appid;
            uint64_t bytes = size_str.empty() ? 0ULL : std::strtoull(size_str.c_str(), nullptr, 10);
            app.estimated_size_kb = bytes / 1024ULL;
            if (!full_dir.empty()) {
                app.is_orphan = (GetFileAttributesW(utf8_to_wide(full_dir).c_str()) == INVALID_FILE_ATTRIBUTES);
            }

            known_names.insert(to_lower_copy(app.name));
            if (!full_dir.empty()) known_dirs.insert(to_lower_copy(full_dir));
            out.push_back(std::move(app));
        }
    }

    // 2. Epic Games Launcher manifests
    fs::path epic_dir = L"C:\\ProgramData\\Epic\\EpicGamesLauncher\\Data\\Manifests";
    std::error_code ec;
    if (fs::exists(epic_dir, ec) && fs::is_directory(epic_dir, ec)) {
        for (const auto& entry : fs::directory_iterator(epic_dir, fs::directory_options::skip_permission_denied, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            if (to_lower_copy(wide_to_utf8(entry.path().extension().wstring())) != ".item") continue;

            std::ifstream ifs(entry.path(), std::ios::binary);
            if (!ifs.is_open()) continue;
            std::string json((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());

            std::string name = parse_json_str_simple(json, "DisplayName");
            std::string loc = normalize_install_path(parse_json_str_simple(json, "InstallLocation"));
            std::string app_name = parse_json_str_simple(json, "AppName");
            uint64_t bytes = parse_json_u64_simple(json, "InstallSize");
            if (name.empty() || app_name.empty()) continue;

            if (known_names.contains(to_lower_copy(name)) ||
                (!loc.empty() && known_dirs.contains(to_lower_copy(loc)))) {
                continue;
            }

            InstalledApp app;
            app.hive = RegHive::GameLauncher;
            app.reg_subkey = "Epic\\" + app_name;
            app.id = "GAME\\Epic\\" + app_name;
            if (!seen_keys.insert(app.id).second) continue;

            app.name = name;
            app.publisher = "Epic Games";
            app.install_location = loc;
            app.estimated_size_kb = bytes / 1024ULL;
            if (!loc.empty()) {
                app.is_orphan = (GetFileAttributesW(utf8_to_wide(loc).c_str()) == INVALID_FILE_ATTRIBUTES);
            }

            known_names.insert(to_lower_copy(app.name));
            if (!loc.empty()) known_dirs.insert(to_lower_copy(loc));
            out.push_back(std::move(app));
        }
    }
}


char extract_drive_letter(const std::string& path) {
    if (path.size() >= 2 && path[1] == ':' && std::isalpha(static_cast<unsigned char>(path[0]))) {
        return static_cast<char>(std::toupper(static_cast<unsigned char>(path[0])));
    }
    return 0;
}

void enumerate_portable_apps(
    const std::vector<std::string>& custom_dirs,
    std::vector<InstalledApp>& out,
    std::unordered_set<std::string>& seen_keys
) {
    namespace fs = std::filesystem;

    std::unordered_set<std::string> known_dirs;
    for (const auto& a : out) {
        if (!a.install_location.empty()) {
            known_dirs.insert(to_lower_copy(a.install_location));
        }
    }

    std::vector<fs::path> roots;
    roots.push_back(L"C:\\Tools");
    roots.push_back(L"C:\\Portable");
    roots.push_back(L"D:\\Tools");
    roots.push_back(L"D:\\Portable");

    PWSTR local_app = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local_app)) && local_app) {
        roots.push_back(fs::path(local_app) / L"Programs");
        CoTaskMemFree(local_app);
    }

    for (const std::string& cdir : custom_dirs) {
        if (!cdir.empty()) roots.push_back(fs::path(utf8_to_wide(cdir)));
    }

    std::error_code ec;
    for (const auto& root : roots) {
        if (!fs::exists(root, ec) || !fs::is_directory(root, ec)) continue;
        for (const auto& entry : fs::directory_iterator(root, fs::directory_options::skip_permission_denied, ec)) {
            DWORD attr = GetFileAttributesW(entry.path().c_str());
            if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_REPARSE_POINT)) continue;

            if (entry.is_directory(ec)) {
                std::string dir_str = normalize_install_path(wide_to_utf8(entry.path().wstring()));
                std::string dir_low = to_lower_copy(dir_str);
                if (known_dirs.contains(dir_low)) continue;

                // Look for a primary executable inside the folder
                std::string primary_exe;
                for (const auto& sub : fs::directory_iterator(entry.path(), fs::directory_options::skip_permission_denied, ec)) {
                    if (!sub.is_regular_file(ec)) continue;
                    std::string ext = to_lower_copy(wide_to_utf8(sub.path().extension().wstring()));
                    if (ext != ".exe") continue;
                    std::string fn_low = to_lower_copy(wide_to_utf8(sub.path().filename().wstring()));
                    if (fn_low.find("unins") != std::string::npos || fn_low.find("crash") != std::string::npos) continue;
                    primary_exe = wide_to_utf8(sub.path().wstring());
                    break;
                }
                if (primary_exe.empty()) continue;

                InstalledApp app;
                app.hive = RegHive::Portable;
                app.id = "PORTABLE\\" + dir_low;
                if (!seen_keys.insert(app.id).second) continue;

                app.name = wide_to_utf8(entry.path().filename().wstring());
                app.publisher = "Portable App";
                app.install_location = dir_str;
                app.display_icon = primary_exe;
                app.drive_letter = extract_drive_letter(dir_str);
                known_dirs.insert(dir_low);
                out.push_back(std::move(app));
            }
        }
    }
}

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (c >= 0x20) out.push_back(static_cast<char>(c));
    }
    return out;
}

std::string url_encode(const std::string& input) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(input.size() * 2);
    for (unsigned char c : input) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') {
            out.push_back(static_cast<char>(c));
        } else if (c == ' ') {
            out.push_back('+');
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 0x0F]);
        }
    }
    return out;
}

std::string csv_escape(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += "\"\"";
        else out.push_back(c);
    }
    out.push_back('"');
    return out;
}

} // namespace

std::string wide_to_utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

std::vector<InstalledApp> scan_installed_apps(const std::vector<std::string>& custom_portable_dirs) {
    std::vector<InstalledApp> apps;
    apps.reserve(360);
    std::unordered_set<std::string> seen;

    constexpr const wchar_t* kUninstallPath = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall";
    enumerate_hive(HKEY_LOCAL_MACHINE, kUninstallPath, KEY_WOW64_64KEY, RegHive::HKLM_64, apps, seen);
    enumerate_hive(HKEY_LOCAL_MACHINE, kUninstallPath, KEY_WOW64_32KEY, RegHive::HKLM_32, apps, seen);
    enumerate_hive(HKEY_CURRENT_USER,  kUninstallPath, 0,               RegHive::HKCU,    apps, seen);
    enumerate_store_apps(apps, seen);
    enumerate_steam_and_epic_games(apps, seen);
    enumerate_portable_apps(custom_portable_dirs, apps, seen);

    for (auto& a : apps) {
        if (a.drive_letter == 0) {
            a.drive_letter = extract_drive_letter(a.install_location);
            if (a.drive_letter == 0) a.drive_letter = extract_drive_letter(a.display_icon);
            if (a.drive_letter == 0) {
                std::string u = a.uninstall_string;
                if (!u.empty() && u.front() == '"') u.erase(u.begin());
                a.drive_letter = extract_drive_letter(u);
            }
        }
    }

    std::sort(apps.begin(), apps.end(), [](const InstalledApp& a, const InstalledApp& b) {
        return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
    });
    return apps;
}

bool launch_uninstaller(const InstalledApp& app, bool quiet, HANDLE* out_process) {
    if (app.hive == RegHive::StoreAppX) {
        if (app.appx_package_full_name.empty()) return false;
        std::wstring cmd = L"powershell.exe -NoProfile -ExecutionPolicy Bypass -Command \"Remove-AppxPackage -Package '"
                         + utf8_to_wide(app.appx_package_full_name) + L"'\"";
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
            return false;
        }
        CloseHandle(pi.hThread);
        if (out_process) *out_process = pi.hProcess;
        else CloseHandle(pi.hProcess);
        return true;
    }

    std::string cmd_utf8 = (quiet && !app.quiet_uninstall_string.empty())
        ? app.quiet_uninstall_string
        : (!app.uninstall_string.empty() ? app.uninstall_string : app.quiet_uninstall_string);

    if (cmd_utf8.empty()) {
        return false;
    }

    if (cmd_utf8.rfind("steam://", 0) == 0) {
        HINSTANCE res = ShellExecuteW(nullptr, L"open", utf8_to_wide(cmd_utf8).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return reinterpret_cast<intptr_t>(res) > 32;
    }

    cmd_utf8 = normalize_msi_command(cmd_utf8, quiet);
    if (quiet && app.quiet_uninstall_string.empty()) {
        std::string lower_cmd = to_lower_copy(cmd_utf8);
        if (lower_cmd.find("unins000.exe") != std::string::npos || lower_cmd.find("unins001.exe") != std::string::npos) {
            if (lower_cmd.find("/verysilent") == std::string::npos && lower_cmd.find("/silent") == std::string::npos) {
                cmd_utf8 += " /VERYSILENT /NORESTART";
            }
        } else if (lower_cmd.find("msiexec") == std::string::npos &&
                   lower_cmd.find(" /s") == std::string::npos &&
                   lower_cmd.find(" -s") == std::string::npos &&
                   lower_cmd.find("/quiet") == std::string::npos) {
            if (lower_cmd.find("uninstall.exe") != std::string::npos || lower_cmd.find("uninst.exe") != std::string::npos) {
                cmd_utf8 += " /S";
            }
        }
    }

    std::wstring cmd = utf8_to_wide(cmd_utf8);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};

    if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        if (out_process) {
            *out_process = pi.hProcess;
        } else {
            CloseHandle(pi.hProcess);
        }
        return true;
    }

    std::wstring exe_path;
    std::wstring args;
    split_command_line(cmd, exe_path, args);

    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    sei.lpFile = exe_path.c_str();
    sei.lpParameters = args.empty() ? nullptr : args.c_str();
    sei.nShow = SW_SHOWNORMAL;

    if (!ShellExecuteExW(&sei)) {
        return false;
    }

    if (out_process) {
        *out_process = sei.hProcess;
    } else if (sei.hProcess) {
        CloseHandle(sei.hProcess);
    }
    return true;
}

bool open_install_folder(const InstalledApp& app) {
    if (app.install_location.empty()) return false;
    std::wstring wpath = utf8_to_wide(app.install_location);
    DWORD attr = GetFileAttributesW(wpath.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) return false;
    HINSTANCE res = ShellExecuteW(nullptr, L"open", wpath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<intptr_t>(res) > 32;
}

bool open_in_regedit(const std::string& full_reg_path) {
    if (full_reg_path.rfind("HKEY_", 0) != 0) return false;
    HKEY key = nullptr;
    if (RegCreateKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Applets\\Regedit",
            0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) == ERROR_SUCCESS) {
        std::wstring last_key = L"Computer\\" + utf8_to_wide(full_reg_path);
        RegSetValueExW(
            key, L"LastKey", 0, REG_SZ,
            reinterpret_cast<const BYTE*>(last_key.c_str()),
            static_cast<DWORD>((last_key.size() + 1) * sizeof(wchar_t))
        );
        RegCloseKey(key);
    }
    HINSTANCE res = ShellExecuteW(nullptr, L"runas", L"regedit.exe", L"-m", nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<intptr_t>(res) > 32;
}

bool open_url(const std::string& url) {
    if (url.empty()) return false;
    std::wstring wurl = utf8_to_wide(url);
    HINSTANCE res = ShellExecuteW(nullptr, L"open", wurl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<intptr_t>(res) > 32;
}

bool search_app_online(const InstalledApp& app) {
    return open_url("https://www.google.com/search?q=" + url_encode(app.name + " " + app.publisher));
}

bool export_apps_csv_to_path(const std::vector<InstalledApp>& apps, const std::string& path_utf8) {
    std::ofstream ofs{ std::filesystem::path(utf8_to_wide(path_utf8)), std::ios::binary | std::ios::trunc };
    if (!ofs.is_open()) return false;

    ofs << "\xEF\xBB\xBF";
    ofs << "Name,Version,Publisher,Type,Drive,SizeKB,InstallDate,InstallLocation\r\n";
    for (const auto& a : apps) {
        std::string drv = a.drive_letter ? (std::string(1, a.drive_letter) + ":") : "";
        ofs << csv_escape(a.name) << ","
            << csv_escape(a.version) << ","
            << csv_escape(a.publisher) << ","
            << csv_escape(a.hive_label()) << ","
            << csv_escape(drv) << ","
            << a.estimated_size_kb << ","
            << csv_escape(format_install_date(a.install_date)) << ","
            << csv_escape(a.install_location) << "\r\n";
    }
    return ofs.good();
}

bool export_apps_csv(const std::vector<InstalledApp>& apps, std::string& out_path) {
    PWSTR desktop = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &desktop)) || !desktop) {
        return false;
    }
    std::wstring wpath = std::wstring(desktop) + L"\\SweepBai_Apps.csv";
    CoTaskMemFree(desktop);

    out_path = wide_to_utf8(wpath);
    return export_apps_csv_to_path(apps, out_path);
}

std::string format_apps_json(const std::vector<InstalledApp>& apps) {
    std::string out = "[\n";
    for (size_t i = 0; i < apps.size(); ++i) {
        const auto& a = apps[i];
        std::string drv = a.drive_letter ? (std::string(1, a.drive_letter) + ":") : "";
        out += "  {";
        out += "\"name\":\"" + json_escape(a.name) + "\",";
        out += "\"version\":\"" + json_escape(a.version) + "\",";
        out += "\"publisher\":\"" + json_escape(a.publisher) + "\",";
        out += "\"type\":\"" + json_escape(a.hive_label()) + "\",";
        out += "\"drive\":\"" + json_escape(drv) + "\",";
        out += "\"size_kb\":" + std::to_string(a.estimated_size_kb) + ",";
        out += "\"install_date\":\"" + json_escape(format_install_date(a.install_date)) + "\",";
        out += "\"install_location\":\"" + json_escape(a.install_location) + "\"";
        out += (i + 1 < apps.size()) ? "},\n" : "}\n";
    }
    out += "]";
    return out;
}

bool export_apps_json(const std::vector<InstalledApp>& apps, const std::string& path_utf8) {
    std::ofstream ofs{ std::filesystem::path(utf8_to_wide(path_utf8)), std::ios::binary | std::ios::trunc };
    if (!ofs.is_open()) return false;
    ofs << format_apps_json(apps);
    return ofs.good();
}

bool export_apps_json_desktop(const std::vector<InstalledApp>& apps, std::string& out_path) {
    PWSTR desktop = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &desktop)) || !desktop) {
        return false;
    }
    std::wstring wpath = std::wstring(desktop) + L"\\SweepBai_Apps.json";
    CoTaskMemFree(desktop);

    out_path = wide_to_utf8(wpath);
    return export_apps_json(apps, out_path);
}

std::string format_size_bytes(uint64_t bytes) {
    char buf[64];
    if (bytes == 0) return "-";
    if (bytes < 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    } else if (bytes < 1024ULL * 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else if (bytes < 1024ULL * 1024ULL * 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else {
        std::snprintf(buf, sizeof(buf), "%.2f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
    }
    return buf;
}

std::string format_size_kb(uint64_t kb) {
    if (kb == 0) return "-";
    return format_size_bytes(kb * 1024ULL);
}

std::string format_install_date(const std::string& yyyymmdd) {
    if (yyyymmdd.size() == 8 && std::all_of(yyyymmdd.begin(), yyyymmdd.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) {
        std::string yyyy = yyyymmdd.substr(0, 4);
        std::string mm = yyyymmdd.substr(4, 2);
        std::string dd = yyyymmdd.substr(6, 2);
        int m = (mm[0] - '0') * 10 + (mm[1] - '0');
        int d = (dd[0] - '0') * 10 + (dd[1] - '0');
        // Fix Squirrel/Electron installers (e.g. Discord) that store YYYYDDMM
        if (m > 12 && d >= 1 && d <= 12) {
            std::swap(mm, dd);
        }
        return yyyy + "-" + mm + "-" + dd;
    }
    return yyyymmdd.empty() ? "-" : yyyymmdd;
}

} // namespace sb
