#include "registry_scanner.hpp"

#include <ShlObj.h>
#include <shellapi.h>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <unordered_set>

namespace fs = std::filesystem;

namespace ub {

namespace {

struct ScopedRegKey {
    HKEY handle = nullptr;
    ScopedRegKey() = default;
    explicit ScopedRegKey(HKEY k) : handle(k) {}
    ~ScopedRegKey() {
        if (handle) RegCloseKey(handle);
    }
    ScopedRegKey(const ScopedRegKey&) = delete;
    ScopedRegKey& operator=(const ScopedRegKey&) = delete;
};

std::wstring read_reg_string(HKEY key, const wchar_t* value_name) {
    DWORD type = 0;
    DWORD size = 0;
    if (RegQueryValueExW(key, value_name, nullptr, &type, nullptr, &size) != ERROR_SUCCESS) return {};
    if ((type != REG_SZ && type != REG_EXPAND_SZ) || size < sizeof(wchar_t)) return {};

    std::wstring buf(size / sizeof(wchar_t), L'\0');
    if (RegQueryValueExW(key, value_name, nullptr, &type, reinterpret_cast<LPBYTE>(buf.data()), &size) != ERROR_SUCCESS) {
        return {};
    }
    while (!buf.empty() && buf.back() == L'\0') buf.pop_back();
    return (type == REG_EXPAND_SZ && !buf.empty()) ? expand_env_w(buf) : buf;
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

void enumerate_hive(
    HKEY root,
    const wchar_t* subkey_path,
    REGSAM sam_flags,
    RegHive hive_tag,
    std::vector<InstalledApp>& out,
    std::unordered_set<std::string>& seen_keys
) {
    HKEY raw_root = nullptr;
    if (RegOpenKeyExW(root, subkey_path, 0, KEY_READ | sam_flags, &raw_root) != ERROR_SUCCESS) return;
    ScopedRegKey uninstall_root(raw_root);

    DWORD subkey_count = 0, max_subkey_len = 0;
    if (RegQueryInfoKeyW(uninstall_root.handle, nullptr, nullptr, nullptr,
                         &subkey_count, &max_subkey_len,
                         nullptr, nullptr, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
        return;
    }
    if (subkey_count > 16384) subkey_count = 16384;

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
        if (display_name.empty()) continue;

        std::wstring uninstall_str = read_reg_string(item_key.handle, L"UninstallString");
        std::wstring quiet_uninstall = read_reg_string(item_key.handle, L"QuietUninstallString");
        std::wstring parent_key = read_reg_string(item_key.handle, L"ParentKeyName");

        bool sys_comp = read_reg_dword(item_key.handle, L"SystemComponent", 0) != 0;
        if (uninstall_str.empty() && quiet_uninstall.empty() && !sys_comp) continue;
        if (!parent_key.empty()) sys_comp = true;

        InstalledApp app;
        app.hive = hive_tag;
        app.reg_subkey = wide_to_utf8(subkey_name);
        app.id = app.full_reg_path();
        if (!seen_keys.insert(app.id).second) continue;

        app.name = wide_to_utf8(display_name);
        app.version = wide_to_utf8(read_reg_string(item_key.handle, L"DisplayVersion"));
        app.publisher = wide_to_utf8(read_reg_string(item_key.handle, L"Publisher"));
        app.install_date = wide_to_utf8(read_reg_string(item_key.handle, L"InstallDate"));

        std::wstring raw_loc = expand_env_w(read_reg_string(item_key.handle, L"InstallLocation"));
        app.install_location = normalize_install_path(wide_to_utf8(raw_loc));
        app.uninstall_string = wide_to_utf8(expand_env_w(uninstall_str));
        app.quiet_uninstall_string = wide_to_utf8(expand_env_w(quiet_uninstall));
        app.display_icon = wide_to_utf8(expand_env_w(read_reg_string(item_key.handle, L"DisplayIcon")));
        app.estimated_size_kb = read_reg_dword(item_key.handle, L"EstimatedSize", 0);
        app.is_system_component = sys_comp;
        app.is_windows_installer = read_reg_dword(item_key.handle, L"WindowsInstaller", 0) != 0;

        if (!app.install_location.empty()) {
            DWORD attr = GetFileAttributesW(utf8_to_wide(app.install_location).c_str());
            app.is_orphan = (attr == INVALID_FILE_ATTRIBUTES);
        }

        out.push_back(std::move(app));
    }
}

void enumerate_store_apps(std::vector<InstalledApp>& out, std::unordered_set<std::string>& seen_keys) {
    constexpr const wchar_t* kAppxPath =
        L"Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\AppModel\\Repository\\Packages";

    HKEY raw_root = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kAppxPath, 0, KEY_READ, &raw_root) != ERROR_SUCCESS) return;
    ScopedRegKey root(raw_root);

    DWORD count = 0, max_len = 0;
    if (RegQueryInfoKeyW(root.handle, nullptr, nullptr, nullptr, &count, &max_len,
                         nullptr, nullptr, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
        return;
    }
    if (count > 4096) count = 4096;

    std::wstring buf(max_len + 2, L'\0');
    for (DWORD i = 0; i < count; ++i) {
        DWORD len = static_cast<DWORD>(buf.size());
        if (RegEnumKeyExW(root.handle, i, buf.data(), &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) continue;

        std::wstring pkg_full(buf.data(), len);
        HKEY raw_pkg = nullptr;
        if (RegOpenKeyExW(root.handle, pkg_full.c_str(), 0, KEY_READ, &raw_pkg) != ERROR_SUCCESS) continue;
        ScopedRegKey pkg_key(raw_pkg);

        std::wstring display = read_reg_string(pkg_key.handle, L"DisplayName");
        std::wstring root_folder = read_reg_string(pkg_key.handle, L"PackageRootFolder");
        if (display.empty() || display.rfind(L"@{", 0) == 0 || display.rfind(L"ms-resource:", 0) == 0) {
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
        if (!seen_keys.insert(app.id).second) continue;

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

void enumerate_steam_and_epic_games(std::vector<InstalledApp>& out, std::unordered_set<std::string>& seen_keys) {
    std::unordered_set<std::string> known_names;
    std::unordered_set<std::string> known_dirs;
    for (const auto& a : out) {
        known_names.insert(to_lower_ascii(a.name));
        if (!a.install_location.empty()) known_dirs.insert(to_lower_ascii(a.install_location));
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
            std::ifstream ifs{ vdf_path, std::ios::binary };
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
                    std::string lib = unescape_vdf_path(std::string_view(content).substr(q1 + 1, q2 - q1 - 1));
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

            std::ifstream ifs{ entry.path(), std::ios::binary };
            if (!ifs.is_open()) continue;
            std::string acf((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());

            std::string appid = parse_vdf_value(acf, "appid");
            std::string name = parse_vdf_value(acf, "name");
            std::string installdir = parse_vdf_value(acf, "installdir");
            std::string size_str = parse_vdf_value(acf, "SizeOnDisk");
            if (appid.empty() || name.empty() || appid == "228980") continue;

            std::string full_dir = installdir.empty()
                ? ""
                : normalize_install_path(wide_to_utf8((steamapps / L"common" / utf8_to_wide(installdir)).wstring()));

            if (known_names.contains(to_lower_ascii(name)) ||
                (!full_dir.empty() && known_dirs.contains(to_lower_ascii(full_dir)))) {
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

            known_names.insert(to_lower_ascii(app.name));
            if (!full_dir.empty()) known_dirs.insert(to_lower_ascii(full_dir));
            out.push_back(std::move(app));
        }
    }

    // 2. Epic Games Launcher manifests
    std::wstring prog_data = get_known_folder_w(FOLDERID_ProgramData);
    fs::path epic_dir = prog_data.empty() ? fs::path(L"C:\\ProgramData\\Epic\\EpicGamesLauncher\\Data\\Manifests") : (fs::path(prog_data) / L"Epic" / L"EpicGamesLauncher" / L"Data" / L"Manifests");
    std::error_code ec;
    if (fs::exists(epic_dir, ec) && fs::is_directory(epic_dir, ec)) {
        for (const auto& entry : fs::directory_iterator(epic_dir, fs::directory_options::skip_permission_denied, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            if (to_lower_ascii(wide_to_utf8(entry.path().extension().wstring())) != ".item") continue;

            std::ifstream ifs{ entry.path(), std::ios::binary };
            if (!ifs.is_open()) continue;
            std::string json((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());

            std::string name = extract_json_string(json, "DisplayName");
            std::string loc = normalize_install_path(extract_json_string(json, "InstallLocation"));
            std::string app_name = extract_json_string(json, "AppName");
            uint64_t bytes = parse_json_u64(json, "InstallSize");
            if (name.empty() || app_name.empty()) continue;

            if (known_names.contains(to_lower_ascii(name)) ||
                (!loc.empty() && known_dirs.contains(to_lower_ascii(loc)))) {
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

            known_names.insert(to_lower_ascii(app.name));
            if (!loc.empty()) known_dirs.insert(to_lower_ascii(loc));
            out.push_back(std::move(app));
        }
    }

    // 3. GOG Galaxy games (HKLM WOW6432Node & 64-bit)
    const REGSAM gog_views[2] = { KEY_WOW64_32KEY, KEY_WOW64_64KEY };
    for (REGSAM view : gog_views) {
        HKEY raw_gog = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\GOG.com\\Games", 0, KEY_READ | view, &raw_gog) != ERROR_SUCCESS) continue;
        ScopedRegKey gog_root(raw_gog);

        DWORD count = 0, max_len = 0;
        if (RegQueryInfoKeyW(gog_root.handle, nullptr, nullptr, nullptr, &count, &max_len,
                             nullptr, nullptr, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) continue;
        if (count > 2048) count = 2048;
        std::wstring buf(max_len + 2, L'\0');
        for (DWORD i = 0; i < count; ++i) {
            DWORD len = static_cast<DWORD>(buf.size());
            if (RegEnumKeyExW(gog_root.handle, i, buf.data(), &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) continue;
            std::wstring sub(buf.data(), len);
            HKEY raw_g = nullptr;
            if (RegOpenKeyExW(gog_root.handle, sub.c_str(), 0, KEY_READ | view, &raw_g) != ERROR_SUCCESS) continue;
            ScopedRegKey g_key(raw_g);

            std::string name = wide_to_utf8(read_reg_string(g_key.handle, L"gameName"));
            std::string loc = normalize_install_path(wide_to_utf8(read_reg_string(g_key.handle, L"path")));
            if (name.empty()) continue;
            if (known_names.contains(to_lower_ascii(name)) || (!loc.empty() && known_dirs.contains(to_lower_ascii(loc)))) continue;

            InstalledApp app;
            app.hive = RegHive::GameLauncher;
            app.reg_subkey = "GOG\\" + wide_to_utf8(sub);
            app.id = "GAME\\GOG\\" + wide_to_utf8(sub);
            if (!seen_keys.insert(app.id).second) continue;

            app.name = name;
            app.publisher = "GOG Galaxy";
            app.version = wide_to_utf8(read_reg_string(g_key.handle, L"ver"));
            app.install_location = loc;
            app.display_icon = wide_to_utf8(read_reg_string(g_key.handle, L"exe"));
            app.uninstall_string = wide_to_utf8(read_reg_string(g_key.handle, L"uninstallCommand"));
            if (!loc.empty()) {
                app.is_orphan = (GetFileAttributesW(utf8_to_wide(loc).c_str()) == INVALID_FILE_ATTRIBUTES);
            }
            known_names.insert(to_lower_ascii(app.name));
            if (!loc.empty()) known_dirs.insert(to_lower_ascii(loc));
            out.push_back(std::move(app));
        }
    }

    // 4. Riot Games (ProgramData\Riot Games\RiotClientInstalls.json + Metadata)
    {
        fs::path riot_root = prog_data.empty()
            ? fs::path(L"C:\\ProgramData\\Riot Games")
            : (fs::path(prog_data) / L"Riot Games");
        fs::path installs_json = riot_root / L"RiotClientInstalls.json";
        std::string riot_client_exe;
        if (fs::exists(installs_json, ec)) {
            std::ifstream ifs{ installs_json, std::ios::binary };
            if (ifs.is_open()) {
                std::string json((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
                riot_client_exe = extract_json_string(json, "rc_live");
                if (riot_client_exe.empty()) riot_client_exe = extract_json_string(json, "rc_default");
            }
        }
        fs::path riot_meta = riot_root / L"Metadata";
        if (fs::exists(riot_meta, ec) && fs::is_directory(riot_meta, ec)) {
            for (const auto& entry : fs::directory_iterator(riot_meta, fs::directory_options::skip_permission_denied, ec)) {
                if (!entry.is_directory(ec)) continue;
                std::string folder = wide_to_utf8(entry.path().filename().wstring());
                if (to_lower_ascii(folder).find("riot_client") != std::string::npos) continue;

                std::string prod_id = folder;
                size_t dot = prod_id.find('.');
                if (dot != std::string::npos) prod_id = prod_id.substr(0, dot);
                if (prod_id.empty()) continue;

                std::string display_name = prod_id;
                std::string low_p = to_lower_ascii(prod_id);
                if (low_p == "valorant") display_name = "VALORANT";
                else if (low_p == "league_of_legends") display_name = "League of Legends";
                else if (low_p == "bacon") display_name = "Legends of Runeterra";
                else if (low_p == "lion") display_name = "2XKO";
                else display_name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(display_name[0])));

                if (known_names.contains(to_lower_ascii(display_name))) continue;

                InstalledApp app;
                app.hive = RegHive::GameLauncher;
                app.reg_subkey = "Riot\\" + folder;
                app.id = "GAME\\Riot\\" + to_lower_ascii(folder);
                if (!seen_keys.insert(app.id).second) continue;

                app.name = display_name;
                app.publisher = "Riot Games";
                app.display_icon = riot_client_exe;
                if (!riot_client_exe.empty()) {
                    app.uninstall_string = "\"" + riot_client_exe + "\" --uninstall-product=" + prod_id + " --uninstall-patchline=live";
                }
                known_names.insert(to_lower_ascii(app.name));
                out.push_back(std::move(app));
            }
        }
    }

    // 5. Xbox / PC Game Pass (X:\XboxGames\*\Content\MicrosoftGame.config)
    {
        DWORD drive_mask = GetLogicalDrives();
        for (int d = 0; d < 26; ++d) {
            if (!(drive_mask & (1u << d))) continue;
            wchar_t root_drv[4] = { static_cast<wchar_t>(L'A' + d), L':', L'\\', L'\0' };
            if (GetDriveTypeW(root_drv) != DRIVE_FIXED) continue;

            fs::path xbox_dir = fs::path(root_drv) / L"XboxGames";
            if (!fs::exists(xbox_dir, ec) || !fs::is_directory(xbox_dir, ec)) continue;

            for (const auto& entry : fs::directory_iterator(xbox_dir, fs::directory_options::skip_permission_denied, ec)) {
                if (!entry.is_directory(ec)) continue;
                fs::path cfg = entry.path() / L"Content" / L"MicrosoftGame.config";
                if (!fs::exists(cfg, ec)) continue;

                std::string name = wide_to_utf8(entry.path().filename().wstring());
                std::string publisher = "Xbox / PC Game Pass";
                std::string version;
                std::ifstream ifs{ cfg, std::ios::binary };
                if (ifs.is_open()) {
                    std::string xml((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
                    std::string dn = parse_xml_attr(xml, "DefaultDisplayName");
                    std::string pn = parse_xml_attr(xml, "PublisherDisplayName");
                    std::string ver = parse_xml_attr(xml, "Version");
                    if (!dn.empty()) name = dn;
                    if (!pn.empty()) publisher = pn;
                    if (!ver.empty()) version = ver;
                }

                std::string loc = normalize_install_path(wide_to_utf8(entry.path().wstring()));
                if (known_names.contains(to_lower_ascii(name)) || known_dirs.contains(to_lower_ascii(loc))) continue;

                InstalledApp app;
                app.hive = RegHive::GameLauncher;
                app.reg_subkey = "Xbox\\" + name;
                app.id = "GAME\\Xbox\\" + to_lower_ascii(loc);
                if (!seen_keys.insert(app.id).second) continue;

                app.name = name;
                app.publisher = publisher;
                app.version = version;
                app.install_location = loc;
                known_names.insert(to_lower_ascii(app.name));
                known_dirs.insert(to_lower_ascii(loc));
                out.push_back(std::move(app));
            }
        }
    }
}

void enumerate_package_managers(std::vector<InstalledApp>& out, std::unordered_set<std::string>& seen_keys) {
    std::error_code ec;

    // 1. Scoop (%USERPROFILE%\scoop\apps and C:\ProgramData\scoop\apps)
    std::vector<fs::path> scoop_roots;
    std::wstring profile = get_known_folder_w(FOLDERID_Profile);
    if (!profile.empty()) scoop_roots.push_back(fs::path(profile) / L"scoop" / L"apps");
    std::wstring prog_data = get_known_folder_w(FOLDERID_ProgramData);
    if (!prog_data.empty()) scoop_roots.push_back(fs::path(prog_data) / L"scoop" / L"apps");

    for (const auto& sroot : scoop_roots) {
        if (!fs::exists(sroot, ec) || !fs::is_directory(sroot, ec)) continue;
        for (const auto& entry : fs::directory_iterator(sroot, fs::directory_options::skip_permission_denied, ec)) {
            if (!entry.is_directory(ec)) continue;
            std::string pkg = wide_to_utf8(entry.path().filename().wstring());
            if (pkg.empty() || to_lower_ascii(pkg) == "scoop") continue;

            std::string id = "PKGMGR\\Scoop\\" + to_lower_ascii(pkg);
            if (!seen_keys.insert(id).second) continue;

            InstalledApp app;
            app.hive = RegHive::PackageManager;
            app.reg_subkey = "Scoop\\" + pkg;
            app.id = std::move(id);
            app.name = pkg;
            app.publisher = "Scoop";
            app.install_location = normalize_install_path(wide_to_utf8(entry.path().wstring()));
            app.uninstall_string = "scoop uninstall " + pkg;
            app.quiet_uninstall_string = app.uninstall_string;

            fs::path manifest = entry.path() / L"current" / L"manifest.json";
            if (fs::exists(manifest, ec)) {
                std::ifstream ifs{ manifest, std::ios::binary };
                if (ifs.is_open()) {
                    std::string json((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
                    app.version = extract_json_string(json, "version");
                }
            }
            out.push_back(std::move(app));
        }
    }

    // 2. Chocolatey (%ProgramData%\chocolatey\lib)
    fs::path choco_lib = prog_data.empty()
        ? fs::path(L"C:\\ProgramData\\chocolatey\\lib")
        : (fs::path(prog_data) / L"chocolatey" / L"lib");
    if (fs::exists(choco_lib, ec) && fs::is_directory(choco_lib, ec)) {
        for (const auto& entry : fs::directory_iterator(choco_lib, fs::directory_options::skip_permission_denied, ec)) {
            if (!entry.is_directory(ec)) continue;
            std::string pkg = wide_to_utf8(entry.path().filename().wstring());
            if (pkg.empty() || to_lower_ascii(pkg) == "chocolatey") continue;

            std::string id = "PKGMGR\\Chocolatey\\" + to_lower_ascii(pkg);
            if (!seen_keys.insert(id).second) continue;

            InstalledApp app;
            app.hive = RegHive::PackageManager;
            app.reg_subkey = "Chocolatey\\" + pkg;
            app.id = std::move(id);
            app.name = pkg;
            app.publisher = "Chocolatey";
            app.install_location = normalize_install_path(wide_to_utf8(entry.path().wstring()));
            app.uninstall_string = "choco uninstall " + pkg + " -y";
            app.quiet_uninstall_string = app.uninstall_string;

            fs::path nuspec = entry.path() / (utf8_to_wide(pkg) + L".nuspec");
            if (fs::exists(nuspec, ec)) {
                std::ifstream ifs{ nuspec, std::ios::binary };
                if (ifs.is_open()) {
                    std::string xml((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
                    std::string ver = parse_xml_tag_value(xml, "version");
                    std::string title = parse_xml_tag_value(xml, "title");
                    if (!ver.empty()) app.version = ver;
                    if (!title.empty()) app.name = title;
                }
            }
            out.push_back(std::move(app));
        }
    }
}

void enumerate_portable_apps(
    const std::vector<std::string>& custom_dirs,
    std::vector<InstalledApp>& out,
    std::unordered_set<std::string>& seen_keys
) {
    std::unordered_set<std::string> known_dirs;
    for (const auto& a : out) {
        if (!a.install_location.empty()) known_dirs.insert(to_lower_ascii(a.install_location));
    }

    std::vector<fs::path> roots = { L"C:\\Tools", L"C:\\Portable", L"D:\\Tools", L"D:\\Portable" };
    std::wstring local_app = get_known_folder_w(FOLDERID_LocalAppData);
    if (!local_app.empty()) roots.push_back(fs::path(local_app) / L"Programs");
    for (const std::string& cdir : custom_dirs) {
        if (!cdir.empty()) roots.push_back(fs::path(utf8_to_wide(cdir)));
    }

    std::error_code ec;
    for (const auto& root : roots) {
        if (!fs::exists(root, ec) || !fs::is_directory(root, ec)) continue;
        for (const auto& entry : fs::directory_iterator(root, fs::directory_options::skip_permission_denied, ec)) {
            DWORD attr = GetFileAttributesW(entry.path().c_str());
            if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
            if (!entry.is_directory(ec)) continue;

            std::string dir_str = normalize_install_path(wide_to_utf8(entry.path().wstring()));
            std::string dir_low = to_lower_ascii(dir_str);
            if (known_dirs.contains(dir_low)) continue;

            std::string primary_exe;
            for (const auto& sub : fs::directory_iterator(entry.path(), fs::directory_options::skip_permission_denied, ec)) {
                if (!sub.is_regular_file(ec)) continue;
                if (to_lower_ascii(wide_to_utf8(sub.path().extension().wstring())) != ".exe") continue;
                std::string fn_low = to_lower_ascii(wide_to_utf8(sub.path().filename().wstring()));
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
    for (wchar_t& c : lower) c = static_cast<wchar_t>(towlower(c));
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

} // namespace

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
    enumerate_package_managers(apps, seen);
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
        a.formatted_date = format_install_date(a.install_date);
        a.formatted_size = format_size_kb(a.estimated_size_kb);
        a.name_lower = to_lower_ascii(a.name);
        a.publisher_lower = to_lower_ascii(a.publisher);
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
                         + utf8_to_wide(escape_powershell_single_quoted(app.appx_package_full_name)) + L"'\"";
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

    // Fallback for Epic Games & Xbox Game Pass titles that omit a direct UninstallString
    if (cmd_utf8.empty() && app.hive == RegHive::GameLauncher) {
        if (app.reg_subkey.rfind("Epic\\", 0) == 0) {
            HINSTANCE res = ShellExecuteW(nullptr, L"open", L"com.epicgames.launcher://apps", nullptr, nullptr, SW_SHOWNORMAL);
            if (reinterpret_cast<intptr_t>(res) > 32) return true;
            HINSTANCE fallback = ShellExecuteW(nullptr, L"open", L"ms-settings:appsfeatures", nullptr, nullptr, SW_SHOWNORMAL);
            return reinterpret_cast<intptr_t>(fallback) > 32;
        }
        if (app.reg_subkey.rfind("Xbox\\", 0) == 0) {
            HINSTANCE res = ShellExecuteW(nullptr, L"open", L"ms-settings:appsfeatures", nullptr, nullptr, SW_SHOWNORMAL);
            return reinterpret_cast<intptr_t>(res) > 32;
        }
    }
    if (cmd_utf8.empty()) return false;

    if (cmd_utf8.rfind("steam://", 0) == 0 ||
        cmd_utf8.rfind("ms-settings:", 0) == 0 ||
        cmd_utf8.rfind("com.epicgames.launcher://", 0) == 0) {
        HINSTANCE res = ShellExecuteW(nullptr, L"open", utf8_to_wide(cmd_utf8).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return reinterpret_cast<intptr_t>(res) > 32;
    }

    if (app.hive == RegHive::PackageManager) {
        std::wstring cmd = L"cmd.exe /c " + utf8_to_wide(cmd_utf8);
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

    if (quiet && app.quiet_uninstall_string.empty()) {
        std::string probe;
        std::wstring exe_probe, args_unused;
        split_command_line(utf8_to_wide(cmd_utf8), exe_probe, args_unused);
        if (!exe_probe.empty()) {
            std::ifstream pfs{ fs::path(exe_probe), std::ios::binary };
            if (pfs.is_open()) {
                constexpr size_t kHeadBytes = 131072;
                constexpr size_t kTailBytes = 65536;
                probe.resize(kHeadBytes, '\0');
                pfs.read(probe.data(), static_cast<std::streamsize>(kHeadBytes));
                probe.resize(static_cast<size_t>(pfs.gcount()));
                pfs.clear();
                pfs.seekg(0, std::ios::end);
                std::streamoff total_len = pfs.tellg();
                if (total_len > static_cast<std::streamoff>(kHeadBytes)) {
                    std::streamoff tail_start = std::max<std::streamoff>(static_cast<std::streamoff>(kHeadBytes), total_len - static_cast<std::streamoff>(kTailBytes));
                    size_t to_read = static_cast<size_t>(total_len - tail_start);
                    std::string tail(to_read, '\0');
                    pfs.seekg(tail_start, std::ios::beg);
                    pfs.read(tail.data(), static_cast<std::streamsize>(to_read));
                    tail.resize(static_cast<size_t>(pfs.gcount()));
                    probe.append(tail);
                }
            }
        }
        InstallerKind kind = detect_installer_kind(cmd_utf8, probe);
        cmd_utf8 = build_silent_uninstall_command(cmd_utf8, kind);
    } else {
        cmd_utf8 = normalize_msi_command(cmd_utf8, quiet);
    }

    cmd_utf8 = quote_unquoted_exe_command(wide_to_utf8(expand_env_w(utf8_to_wide(cmd_utf8))));
    std::wstring cmd = utf8_to_wide(cmd_utf8);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};

    if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        if (out_process) *out_process = pi.hProcess;
        else CloseHandle(pi.hProcess);
        return true;
    }

    std::wstring exe_path, args;
    split_command_line(cmd, exe_path, args);

    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    sei.lpFile = exe_path.c_str();
    sei.lpParameters = args.empty() ? nullptr : args.c_str();
    sei.nShow = SW_SHOWNORMAL;

    if (!ShellExecuteExW(&sei)) return false;
    if (out_process) *out_process = sei.hProcess;
    else if (sei.hProcess) CloseHandle(sei.hProcess);
    return true;
}

bool open_install_folder(const InstalledApp& app) {
    if (app.install_location.empty()) return false;
    std::wstring wpath = utf8_to_wide(app.install_location);
    if (GetFileAttributesW(wpath.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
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
    HINSTANCE res = ShellExecuteW(nullptr, L"open", utf8_to_wide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<intptr_t>(res) > 32;
}

bool search_app_online(const InstalledApp& app) {
    return open_url("https://www.google.com/search?q=" + url_encode(app.name + " " + app.publisher));
}

bool export_apps_csv_to_path(const std::vector<InstalledApp>& apps, const std::string& path_utf8) {
    std::ofstream ofs{ fs::path(utf8_to_wide(path_utf8)), std::ios::binary | std::ios::trunc };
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

std::string format_apps_json(const std::vector<InstalledApp>& apps) {
    std::string out;
    out.reserve(apps.size() * 220 + 16);
    out = "[\n";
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
    std::ofstream ofs{ fs::path(utf8_to_wide(path_utf8)), std::ios::binary | std::ios::trunc };
    if (!ofs.is_open()) return false;
    ofs << format_apps_json(apps);
    return ofs.good();
}


} // namespace ub
