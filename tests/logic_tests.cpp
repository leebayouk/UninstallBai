#include "../src/logic.hpp"

#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failed = 0;
int g_passed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define EXPECT(expr) check((expr), #expr, __LINE__)

void test_semver() {
    auto v1 = ub::parse_semver("v1.2.3");
    EXPECT(v1.major == 1 && v1.minor == 2 && v1.patch == 3);

    auto v2 = ub::parse_semver("10.0.42");
    EXPECT(v2.major == 10 && v2.minor == 0 && v2.patch == 42);

    auto v3 = ub::parse_semver("invalid");
    EXPECT(v3.major == 0 && v3.minor == 0 && v3.patch == 0);

    EXPECT(ub::is_newer_version("v1.2.1", "1.2.0"));
    EXPECT(ub::is_newer_version("2.0.0", "1.9.9"));
    EXPECT(!ub::is_newer_version("1.2.0", "1.2.0"));
    EXPECT(!ub::is_newer_version("v1.1.9", "1.2.0"));
}

void test_dates_and_sizes() {
    EXPECT(ub::format_install_date("20261214") == "2026-12-14");
    // Discord / Squirrel YYYYDDMM bug fix
    EXPECT(ub::format_install_date("20262011") == "2026-11-20");
    EXPECT(ub::format_install_date("") == "-");
    EXPECT(ub::format_install_date("2026-05-01") == "2026-05-01");

    EXPECT(ub::format_size_bytes(0) == "-");
    EXPECT(ub::format_size_bytes(512) == "512 B");
    EXPECT(ub::format_size_bytes(2048) == "2.0 KB");
    EXPECT(ub::format_size_kb(1024) == "1.0 MB");
    EXPECT(ub::format_size_kb(1024ULL * 1024ULL) == "1.00 GB");
}

void test_paths_and_safety() {
    EXPECT(ub::normalize_install_path(" \"C:\\Program Files\\MyApp\\\" ") == "C:\\Program Files\\MyApp");
    EXPECT(ub::normalize_install_path("C:\\") == "C:\\");
    EXPECT(ub::extract_drive_letter("d:\\Games\\Cyberpunk") == 'D');
    EXPECT(ub::extract_drive_letter("relative\\path") == 0);

    EXPECT(ub::is_protected_path_utf8("C:\\"));
    EXPECT(ub::is_protected_path_utf8("C:\\Windows"));
    EXPECT(ub::is_protected_path_utf8("C:\\Windows\\System32\\drivers"));
    EXPECT(ub::is_protected_path_utf8("C:\\Program Files\\"));
    EXPECT(ub::is_protected_path_utf8("C:\\Program Files (x86)"));
    EXPECT(ub::is_protected_path_utf8("C:\\Program Files\\Common Files\\Shared"));
    EXPECT(ub::is_protected_path_utf8("C:\\ProgramData\\Microsoft\\Windows"));
    EXPECT(ub::is_protected_path_utf8("C:\\Users"));
    EXPECT(!ub::is_protected_path_utf8("C:\\Program Files\\UninstallBai"));
    EXPECT(!ub::is_protected_path_utf8("D:\\Games\\Cyberpunk 2077"));
}

void test_tokens_and_confidence() {
    EXPECT(ub::is_blocked_token("win"));
    EXPECT(ub::is_blocked_token("microsoft"));
    EXPECT(ub::is_blocked_token("steam"));
    EXPECT(!ub::is_blocked_token("uninstallbai"));
    EXPECT(!ub::is_blocked_token("discord"));

    std::vector<std::string> tokens = { "cyberpunk 2077", "cyberpunk" };
    EXPECT(ub::match_token_confidence("Cyberpunk 2077", tokens) == 2);
    EXPECT(ub::match_token_confidence("MyCyberpunkSave", tokens) == 1);
    EXPECT(ub::match_token_confidence("UnrelatedApp", tokens) == 0);
}

void test_msi_rewrite() {
    EXPECT(ub::normalize_msi_command("MsiExec.exe /I{1234-ABCD}", false) == "MsiExec.exe /X{1234-ABCD}");
    EXPECT(ub::normalize_msi_command("msiexec.exe -i {1234}", true) == "msiexec.exe -X {1234} /qn");
    EXPECT(ub::normalize_msi_command("msiexec.exe /X{1234} /quiet", true) == "msiexec.exe /X{1234} /quiet");
    EXPECT(ub::normalize_msi_command("\"C:\\App\\unins000.exe\"", true) == "\"C:\\App\\unins000.exe\"");
}

void test_json_csv_url_vdf() {
    const std::string sample = R"({"tag_name":"v1.2.0","body":"Line1\n\"Quoted\"","assets":[{"browser_download_url":"https://example.com/UninstallBai.exe"},{"browser_download_url":"https://example.com/UninstallBai.exe.sha256"}],"InstallSize":9876543210})";
    EXPECT(ub::extract_json_string(sample, "tag_name") == "v1.2.0");
    EXPECT(ub::extract_json_string(sample, "body") == "Line1\n\"Quoted\"");

    size_t next = 0;
    std::string u1 = ub::extract_json_string(sample, "browser_download_url", 0, &next);
    std::string u2 = ub::extract_json_string(sample, "browser_download_url", next, &next);
    EXPECT(u1 == "https://example.com/UninstallBai.exe");
    EXPECT(u2 == "https://example.com/UninstallBai.exe.sha256");
    EXPECT(ub::parse_json_u64(sample, "InstallSize") == 9876543210ULL);

    EXPECT(ub::json_escape("A\"B\\C\nD") == "A\\\"B\\\\C\\nD");
    EXPECT(ub::csv_escape("Hello, \"World\"") == "\"Hello, \"\"World\"\"\"");
    EXPECT(ub::url_encode("C++ & Tools") == "C%2B%2B+%26+Tools");

    const std::string vdf = "\"AppState\"\n{\n  \"appid\" \"1091500\"\n  \"name\" \"Cyberpunk 2077\"\n  \"path\" \"D:\\\\SteamLibrary\"\n}";
    EXPECT(ub::parse_vdf_value(vdf, "appid") == "1091500");
    EXPECT(ub::parse_vdf_value(vdf, "name") == "Cyberpunk 2077");
    EXPECT(ub::unescape_vdf_path(ub::parse_vdf_value(vdf, "path")) == "D:\\SteamLibrary");
}

void test_winget_parser() {
    const std::string out =
        "Name                    Id                      Version    Available  Source\n"
        "----------------------------------------------------------------------------\n"
        "Visual Studio Code      Microsoft.VSCode        1.95.0     1.96.2     winget\n"
        "Discord                 Discord.Discord         1.0.9160   1.0.9175   winget\n"
        "2 upgrades available.\n";

    auto list = ub::parse_winget_upgrade_output(out);
    EXPECT(list.size() == 2);
    if (list.size() == 2) {
        EXPECT(list[0].name == "Visual Studio Code");
        EXPECT(list[0].id == "Microsoft.VSCode");
        EXPECT(list[0].current_version == "1.95.0");
        EXPECT(list[0].available_version == "1.96.2");
        EXPECT(list[1].name == "Discord");
        EXPECT(list[1].id == "Discord.Discord");
        EXPECT(list[1].available_version == "1.0.9175");
    }
}

void test_misc_helpers() {
    EXPECT(ub::icontains("Adobe Photoshop 2024", "photo"));
    EXPECT(!ub::icontains("Discord", "steam"));
    EXPECT(ub::trim_copy("  hello \r\n") == "hello");
    EXPECT(ub::sanitize_field("a\tb\nc") == "a b c");
    EXPECT(ub::sanitize_filename("My App: v1.0/test!") == "My_App_v10test");
    EXPECT(ub::sanitize_filename("!!!") == "backup");
}


void test_additional_edge_cases() {
    EXPECT(ub::parse_semver("V2.10.0").major == 2 && ub::parse_semver("V2.10.0").minor == 10);
    EXPECT(ub::extract_json_string(R"({"empty":"","num":5})", "empty").empty());
    EXPECT(ub::parse_json_u64(R"({"InstallSize": "4096"})", "InstallSize") == 4096ULL);
    EXPECT(ub::is_protected_path_utf8("c:/windows/system32/cmd.exe"));
    EXPECT(!ub::is_protected_path_utf8("E:\\Apps\\MyUtility"));
    EXPECT(ub::parse_winget_upgrade_output("No applicable upgrade found.\n").empty());
}


void test_v130_installer_and_parsers() {
    EXPECT(ub::detect_installer_kind("MsiExec.exe /I{1234}") == ub::InstallerKind::MSI);
    EXPECT(ub::detect_installer_kind("\"C:\\App\\unins000.exe\"") == ub::InstallerKind::InnoSetup);
    EXPECT(ub::detect_installer_kind("\"C:\\Users\\Me\\AppData\\Local\\Discord\\Update.exe\" --uninstall") == ub::InstallerKind::Squirrel);
    EXPECT(ub::detect_installer_kind("C:\\ProgramData\\Package Cache\\{abc}\\setup.exe") == ub::InstallerKind::WiXBurn);
    EXPECT(ub::detect_installer_kind("C:\\App\\setup.exe", "...Nullsoft Install System...") == ub::InstallerKind::NSIS);
    EXPECT(ub::detect_installer_kind("C:\\App\\setup.exe", "...InstallShield...") == ub::InstallerKind::InstallShield);

    EXPECT(ub::build_silent_uninstall_command("MsiExec.exe /I{1234}", ub::InstallerKind::MSI) == "MsiExec.exe /X{1234} /qn /norestart");
    EXPECT(ub::build_silent_uninstall_command("unins000.exe", ub::InstallerKind::InnoSetup) == "unins000.exe /VERYSILENT /SUPPRESSMSGBOXES /NORESTART");
    EXPECT(ub::build_silent_uninstall_command("uninstall.exe", ub::InstallerKind::NSIS) == "uninstall.exe /S");
    EXPECT(ub::build_silent_uninstall_command("setup.exe", ub::InstallerKind::WiXBurn) == "setup.exe /uninstall /quiet /norestart");
    EXPECT(ub::build_silent_uninstall_command("Update.exe --uninstall", ub::InstallerKind::Squirrel) == "Update.exe --uninstall -s");

    EXPECT(ub::build_winget_uninstall_args("Microsoft.VSCode", true, true) ==
           "uninstall --id \"Microsoft.VSCode\" --exact --silent --force --accept-source-agreements --purge");
    EXPECT(ub::build_winget_uninstall_args("Discord", false, false) ==
           "uninstall --name \"Discord\" --silent --force --accept-source-agreements");

    const std::string dism_sample =
        "Feature Name | State\n"
        "-------------------------------------------- | ----------------\n"
        "Microsoft-Windows-Subsystem-Linux            | Enabled\n"
        "TelnetClient                                 | Disabled\n"
        "VirtualMachinePlatform                       | Enable Pending\n";
    auto feats = ub::parse_dism_features_output(dism_sample);
    EXPECT(feats.size() == 3);
    if (feats.size() == 3) {
        EXPECT(feats[0].name == "Microsoft-Windows-Subsystem-Linux" && feats[0].enabled);
        EXPECT(feats[1].name == "TelnetClient" && !feats[1].enabled);
        EXPECT(feats[2].name == "VirtualMachinePlatform" && feats[2].enabled);
    }

    const std::string appx_sample =
        "Microsoft.BingNews\tMicrosoft.BingNews_4.2.27001.0_neutral_~_8wekyb3d8bbwe\t4.2.27001.0\n"
        "Microsoft.XboxApp\tMicrosoft.XboxApp_48.89.25001.0_neutral_~_8wekyb3d8bbwe\t4.8.25001.0\n";
    auto appx = ub::parse_provisioned_appx_output(appx_sample);
    EXPECT(appx.size() == 2);
    if (appx.size() == 2) {
        EXPECT(appx[0].display_name == "Microsoft.BingNews");
        EXPECT(appx[1].version == "4.8.25001.0");
    }

    const std::string game_xml = "<Game><ShellVisuals DefaultDisplayName=\"Halo Infinite\" PublisherDisplayName=\"Xbox Game Studios\"/></Game>";
    EXPECT(ub::parse_xml_attr(game_xml, "DefaultDisplayName") == "Halo Infinite");
    EXPECT(ub::parse_xml_tag_value("<package><metadata><version>2.4.1</version></metadata></package>", "version") == "2.4.1");

    ub::SizeCacheEntry e{ 133700000000000000ULL, 512000ULL };
    std::string line = ub::format_size_cache_line("c:\\program files\\demo", e);
    std::string key_out;
    ub::SizeCacheEntry e_out;
    EXPECT(ub::parse_size_cache_line(line, key_out, e_out));
    EXPECT(key_out == "c:\\program files\\demo" && e_out.mtime == e.mtime && e_out.size_kb == e.size_kb);
    EXPECT(ub::fnv1a_64_hex("AppA").size() == 16);
    EXPECT(ub::fnv1a_64_hex("AppA") != ub::fnv1a_64_hex("AppB"));
}


void test_v131_command_safety() {
    EXPECT(ub::is_safe_feature_name("Microsoft-Windows-Subsystem-Linux"));
    EXPECT(ub::is_safe_feature_name("NetFx3"));
    EXPECT(ub::is_safe_feature_name("IIS-WebServerRole_1.0"));
    EXPECT(!ub::is_safe_feature_name(""));
    EXPECT(!ub::is_safe_feature_name("NetFx3 & calc.exe"));
    EXPECT(!ub::is_safe_feature_name("Feature;whoami"));
    EXPECT(!ub::is_safe_feature_name("Feature/All"));

    EXPECT(ub::escape_powershell_single_quoted("Simple.Pkg_1.0") == "Simple.Pkg_1.0");
    EXPECT(ub::escape_powershell_single_quoted("O'Brien's\r\nPkg") == "O''Brien''sPkg");
}


void test_v132_progress_and_layout() {
    EXPECT(ub::compute_batch_progress(0, 4, 0.5f) > 0.12f && ub::compute_batch_progress(0, 4, 0.5f) < 0.13f);
    EXPECT(ub::compute_batch_progress(3, 4, 1.0f) == 1.0f);
    EXPECT(ub::compute_batch_progress(0, 0, 0.2f) == 1.0f);
    EXPECT(ub::compute_batch_progress(2, 4, 0.0f) == 0.5f);

    EXPECT(ub::clamp_drawer_width(200.0f, 1280.0f, 1.0f) == 310.0f);
    EXPECT(ub::clamp_drawer_width(700.0f, 1280.0f, 1.0f) == 520.0f);
    EXPECT(ub::clamp_drawer_width(400.0f, 1280.0f, 1.0f) == 400.0f);
    EXPECT(ub::clamp_drawer_width(400.0f, 600.0f, 1.0f) == 288.0f);
}


void test_v133_backup_and_version_helpers() {
    std::string b1 = ub::make_unique_backup_stem("Adobe Photoshop 2024", "20261221_063000", 1);
    std::string b2 = ub::make_unique_backup_stem("Adobe Photoshop 2024", "20261221_063000", 2);
    EXPECT(b1 != b2);
    EXPECT(b1.ends_with("_001"));
    EXPECT(b2.ends_with("_002"));
    EXPECT(b1.find('/') == std::string::npos && b1.find('\\') == std::string::npos);

    std::string b3 = ub::make_unique_backup_stem("App:Name*Bad?", "20261221_063000", 42);
    EXPECT(b3.find(':') == std::string::npos && b3.find('*') == std::string::npos && b3.ends_with("_042"));

    EXPECT(ub::detect_installer_kind("C:\\Custom\\remove.exe", "padding...JR.Inno.Setup...tail") == ub::InstallerKind::InnoSetup);
    EXPECT(ub::detect_installer_kind("C:\\Custom\\remove.exe", "padding....wixburn...tail") == ub::InstallerKind::WiXBurn);
}


void test_v134_force_remove_safety() {
    EXPECT(ub::is_protected_path_utf8("C:\\Users\\Admin"));
    EXPECT(ub::is_protected_path_utf8("C:\\Users\\Admin\\Desktop"));
    EXPECT(ub::is_protected_path_utf8("C:\\Users\\Admin\\Downloads"));
    EXPECT(ub::is_protected_path_utf8("C:\\Users\\Admin\\AppData\\Local\\Programs"));
    EXPECT(ub::is_protected_path_utf8("C:\\GAMES"));
    EXPECT(!ub::is_protected_path_utf8("C:\\GAMES\\Dota 2"));

    auto vs_tokens = ub::build_app_search_tokens("Visual Studio Code", "Microsoft VS Code");
    EXPECT(ub::match_leftover_confidence("Visual Studio", vs_tokens) == 0);
    EXPECT(ub::match_leftover_confidence("Visual C++", vs_tokens) == 0);
    EXPECT(ub::match_leftover_confidence("Visual Studio Code", vs_tokens) == 2);
    EXPECT(ub::match_leftover_confidence("Microsoft VS Code", vs_tokens) == 2);

    auto riot_tokens = ub::build_app_search_tokens("Riot Vanguard", "Riot Vanguard");
    EXPECT(ub::match_leftover_confidence("Riot Games", riot_tokens) == 0);
    EXPECT(ub::match_leftover_confidence("Riot Vanguard", riot_tokens) == 2);

    std::vector<std::string> stream_toks = { "stream" };
    EXPECT(ub::match_leftover_confidence("upstream", stream_toks) == 0);
    EXPECT(ub::match_leftover_confidence("stream-cache", stream_toks) == 1);
    EXPECT(ub::match_leftover_confidence("MyStreamApp", stream_toks) == 1);

    std::vector<std::string> other_apps = { "C:\\GAMES\\Dota 2", "C:\\Program Files\\Adobe\\Adobe Premiere" };
    EXPECT(ub::is_path_owned_by_other_app("C:\\GAMES", other_apps));
    EXPECT(ub::is_path_owned_by_other_app("C:\\GAMES\\Dota 2", other_apps));
    EXPECT(ub::is_path_owned_by_other_app("C:\\GAMES\\Dota 2\\game", other_apps));
    EXPECT(ub::is_path_owned_by_other_app("C:\\Program Files\\Adobe", other_apps));
    EXPECT(!ub::is_path_owned_by_other_app("C:\\GAMES\\UnrelatedGame", other_apps));
    EXPECT(!ub::is_path_owned_by_other_app("C:\\Program Files\\Adobe\\Adobe Photoshop", other_apps));
}


void test_v137_registry_cleaner_helpers() {
    EXPECT(ub::extract_registry_file_target("\"C:\\Program Files\\MyApp\\app.exe\",0") == "C:\\Program Files\\MyApp\\app.exe");
    EXPECT(ub::extract_registry_file_target("D:\\Games\\Demo\\game.exe.FriendlyAppName") == "D:\\Games\\Demo\\game.exe");
    EXPECT(ub::extract_registry_file_target("D:\\Games\\Demo\\game.exe.ApplicationCompany") == "D:\\Games\\Demo\\game.exe");
    EXPECT(ub::extract_registry_file_target("%ProgramFiles%\\App\\app.exe").empty());
    EXPECT(ub::extract_registry_file_target("C:\\Windows\\System32\\msiexec.exe").empty());
    EXPECT(ub::extract_registry_file_target("\\\\server\\share\\tool.exe").empty());

    EXPECT(ub::is_safe_reg_cleaner_target("C:\\Program Files\\OldApp\\old.dll"));
    EXPECT(ub::is_safe_reg_cleaner_target("D:\\Tools\\demo.exe"));
    EXPECT(!ub::is_safe_reg_cleaner_target("C:\\Windows\\System32\\kernel32.dll"));
    EXPECT(!ub::is_safe_reg_cleaner_target("C:\\Program Files\\WindowsApps\\App\\app.exe"));
    EXPECT(!ub::is_safe_reg_cleaner_target("relative\\path.exe"));
}


void test_v1311_audit_guards() {
    EXPECT(ub::is_protected_path_utf8("C:/Users/Admin/Desktop/"));
    EXPECT(ub::is_protected_path_utf8("C:\\Users\\Admin\\AppData\\Local\\Temp\\"));
    EXPECT(ub::is_protected_path_utf8("D:/Games/"));
    EXPECT(!ub::is_protected_path_utf8("D:/Games/SampleApp/"));

    EXPECT(ub::extract_registry_file_target("\"D:\\Apps\\Tool\\tool.exe\",-101") == "D:\\Apps\\Tool\\tool.exe");
    EXPECT(ub::extract_registry_file_target("C:\\Windows\\System32\\rundll32.exe").empty());
    EXPECT(ub::normalize_path_key("C:/Program Files/Demo///") == "c:\\program files\\demo");
}


void test_v200_core_helpers() {
    // Version formatting without double 'v'
    EXPECT(ub::format_version_display("").empty());
    EXPECT(ub::format_version_display("2.4.2") == "v2.4.2");
    EXPECT(ub::format_version_display("v2.4.2") == "v2.4.2");
    EXPECT(ub::format_version_display("V1.0.0") == "V1.0.0");

    // Unified .exe path extractor
    EXPECT(ub::extract_exe_path_utf8("\"C:\\Program Files\\App\\app.exe\",0", true) == "C:\\Program Files\\App\\app.exe");
    EXPECT(ub::extract_exe_path_utf8("C:\\Program Files\\App\\uninst.exe /S", true) == "C:\\Program Files\\App\\uninst.exe");
    EXPECT(ub::extract_exe_path_utf8("C:\\Windows\\System32\\msiexec.exe /x {1234}", true).empty());
    EXPECT(ub::extract_exe_path_utf8("C:\\Windows\\System32\\msiexec.exe /x {1234}", false) == "C:\\Windows\\System32\\msiexec.exe");

    // Unquoted path quoting for CreateProcessW safety
    EXPECT(ub::quote_unquoted_exe_command("C:\\Program Files\\My App\\uninst.exe /S") == "\"C:\\Program Files\\My App\\uninst.exe\" /S");
    EXPECT(ub::quote_unquoted_exe_command("\"C:\\Program Files\\My App\\uninst.exe\" /S") == "\"C:\\Program Files\\My App\\uninst.exe\" /S");
    EXPECT(ub::quote_unquoted_exe_command("C:\\Tools\\uninst.exe /S") == "C:\\Tools\\uninst.exe /S");

    // Sort comparators always sink unknown sizes/dates to bottom
    EXPECT(ub::compare_optional_size_kb(500, 0, true));
    EXPECT(ub::compare_optional_size_kb(500, 0, false));
    EXPECT(!ub::compare_optional_size_kb(0, 500, true));
    EXPECT(!ub::compare_optional_size_kb(0, 500, false));
    EXPECT(ub::compare_optional_size_kb(100, 200, true));
    EXPECT(ub::compare_optional_size_kb(200, 100, false));

    EXPECT(ub::compare_optional_date("2026-01-01", "-", true));
    EXPECT(ub::compare_optional_date("2026-01-01", "-", false));
    EXPECT(!ub::compare_optional_date("-", "2026-01-01", true));
    EXPECT(!ub::compare_optional_date("", "2026-01-01", false));
    EXPECT(ub::compare_optional_date("2025-12-01", "2026-01-01", true));
    EXPECT(ub::compare_optional_date("2026-01-01", "2025-12-01", false));

    // Window rect clamping to visible work area
    int ox = 0, oy = 0, ow = 0, oh = 0;
    ub::clamp_window_rect_to_work_area(-200, -100, 1200, 800, 0, 0, 1920, 1040, 880, 520, ox, oy, ow, oh);
    EXPECT(ox == 0 && oy == 0 && ow == 1200 && oh == 800);
    ub::clamp_window_rect_to_work_area(1500, 900, 1200, 800, 0, 0, 1920, 1040, 880, 520, ox, oy, ow, oh);
    EXPECT(ox == 720 && oy == 240 && ow == 1200 && oh == 800);
}


void test_v201_framework_filter() {
    EXPECT(ub::is_store_framework_package("Microsoft.VCLibs.140.00_14.0.33519.0_x64__8wekyb3d8bbwe"));
    EXPECT(ub::is_store_framework_package("Microsoft.WindowsAppRuntime.1.6_6000.318.2202.0_x64__8wekyb3d8bbwe"));
    EXPECT(ub::is_store_framework_package("Microsoft.DirectXRuntime_9.29.1974.0_x64__8wekyb3d8bbwe"));
    EXPECT(ub::is_store_framework_package("Microsoft.HEIFImageExtension_1.1.861.0_x64__8wekyb3d8bbwe"));
    EXPECT(!ub::is_store_framework_package("SpotifyAB.SpotifyMusic_1.2.48.0_x64__zpdnekdrzrea0"));
    EXPECT(!ub::is_store_framework_package("Microsoft.WindowsTerminal_1.21.2911.0_x64__8wekyb3d8bbwe"));
}

} // namespace

int main() {
    test_semver();
    test_dates_and_sizes();
    test_paths_and_safety();
    test_tokens_and_confidence();
    test_msi_rewrite();
    test_json_csv_url_vdf();
    test_winget_parser();
    test_misc_helpers();
    test_additional_edge_cases();
    test_v130_installer_and_parsers();
    test_v131_command_safety();
    test_v132_progress_and_layout();
    test_v133_backup_and_version_helpers();
    test_v134_force_remove_safety();
    test_v137_registry_cleaner_helpers();
    test_v1311_audit_guards();
    test_v200_core_helpers();
    test_v201_framework_filter();

    std::cout << "UninstallBaiLogicTests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return g_failed == 0 ? 0 : 1;
}
