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

    std::cout << "UninstallBaiLogicTests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return g_failed == 0 ? 0 : 1;
}
