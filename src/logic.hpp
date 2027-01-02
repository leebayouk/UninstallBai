#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace ub {

struct WingetUpgradeInfo {
    std::string name;
    std::string id;
    std::string current_version;
    std::string available_version;
};

struct WingetCheckResult {
    std::vector<WingetUpgradeInfo> upgrades;
    std::string error;
};

struct SemVer {
    int major = 0;
    int minor = 0;
    int patch = 0;
};

inline std::string to_lower_ascii(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

inline std::string trim_copy(std::string_view s) {
    size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
    size_t e = s.size();
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
    return std::string(s.substr(b, e - b));
}

inline bool icontains(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) return true;
    auto it = std::search(
        haystack.begin(), haystack.end(),
        needle.begin(), needle.end(),
        [](char a, char b) {
            return std::tolower(static_cast<unsigned char>(a)) ==
                   std::tolower(static_cast<unsigned char>(b));
        }
    );
    return it != haystack.end();
}

inline SemVer parse_semver(std::string_view s) {
    if (!s.empty() && (s.front() == 'v' || s.front() == 'V')) {
        s.remove_prefix(1);
    }
    SemVer v{};
    int parts[3] = { 0, 0, 0 };
    int idx = 0;
    size_t i = 0;
    while (i < s.size() && idx < 3) {
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) break;
        int val = 0;
        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) {
            val = val * 10 + (s[i] - '0');
            ++i;
        }
        parts[idx++] = val;
        if (i < s.size() && s[i] == '.') ++i;
        else break;
    }
    v.major = parts[0];
    v.minor = parts[1];
    v.patch = parts[2];
    return v;
}

inline bool is_newer_version(std::string_view latest, std::string_view current) {
    SemVer a = parse_semver(latest);
    SemVer b = parse_semver(current);
    if (a.major != b.major) return a.major > b.major;
    if (a.minor != b.minor) return a.minor > b.minor;
    return a.patch > b.patch;
}

inline std::string extract_json_string(
    std::string_view json,
    std::string_view key,
    size_t start_pos = 0,
    size_t* out_end = nullptr
) {
    std::string pattern;
    pattern.reserve(key.size() + 2);
    pattern.push_back('"');
    pattern.append(key);
    pattern.push_back('"');

    size_t pos = json.find(pattern, start_pos);
    if (pos == std::string_view::npos) return {};
    pos = json.find(':', pos + pattern.size());
    if (pos == std::string_view::npos) return {};
    pos = json.find('"', pos + 1);
    if (pos == std::string_view::npos) return {};
    ++pos;

    std::string result;
    bool escaped = false;
    for (size_t i = pos; i < json.size(); ++i) {
        char c = json[i];
        if (escaped) {
            if (c == 'n') result.push_back('\n');
            else if (c == 'r') {}
            else if (c == 't') result.push_back('\t');
            else result.push_back(c);
            escaped = false;
        } else if (c == '\\') {
            escaped = true;
        } else if (c == '"') {
            if (out_end) *out_end = i + 1;
            return result;
        } else {
            result.push_back(c);
        }
    }
    return {};
}

inline uint64_t parse_json_u64(std::string_view json, std::string_view key) {
    std::string pat;
    pat.reserve(key.size() + 2);
    pat.push_back('"');
    pat.append(key);
    pat.push_back('"');

    size_t pos = json.find(pat);
    if (pos == std::string_view::npos) return 0;
    pos = json.find(':', pos + pat.size());
    if (pos == std::string_view::npos) return 0;
    ++pos;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '"')) ++pos;
    uint64_t val = 0;
    while (pos < json.size() && std::isdigit(static_cast<unsigned char>(json[pos]))) {
        val = val * 10ULL + static_cast<uint64_t>(json[pos] - '0');
        ++pos;
    }
    return val;
}

inline std::string json_escape(std::string_view s) {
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

inline std::string csv_escape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 2);
    out.push_back('"');
    for (char c : s) {
        if (c == '"') out += "\"\"";
        else out.push_back(c);
    }
    out.push_back('"');
    return out;
}

inline std::string url_encode(std::string_view input) {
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

inline std::string normalize_install_path(std::string p) {
    while (!p.empty() && (p.front() == '"' || p.front() == ' ')) p.erase(p.begin());
    while (!p.empty() && (p.back() == '"' || p.back() == ' ')) p.pop_back();
    while (p.size() > 3 && (p.back() == '\\' || p.back() == '/')) p.pop_back();
    return p;
}

inline char extract_drive_letter(std::string_view path) {
    if (path.size() >= 2 && path[1] == ':' && std::isalpha(static_cast<unsigned char>(path[0]))) {
        return static_cast<char>(std::toupper(static_cast<unsigned char>(path[0])));
    }
    return 0;
}

inline std::string format_size_bytes(uint64_t bytes) {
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

inline std::string format_size_kb(uint64_t kb) {
    if (kb == 0) return "-";
    return format_size_bytes(kb * 1024ULL);
}

inline std::string format_install_date(std::string_view yyyymmdd) {
    if (yyyymmdd.size() == 8 && std::all_of(yyyymmdd.begin(), yyyymmdd.end(),
            [](unsigned char c) { return std::isdigit(c) != 0; })) {
        std::string yyyy(yyyymmdd.substr(0, 4));
        std::string mm(yyyymmdd.substr(4, 2));
        std::string dd(yyyymmdd.substr(6, 2));
        int m = (mm[0] - '0') * 10 + (mm[1] - '0');
        int d = (dd[0] - '0') * 10 + (dd[1] - '0');
        // Fix Squirrel/Electron installers (e.g. Discord) that store YYYYDDMM
        if (m > 12 && d >= 1 && d <= 12) {
            std::swap(mm, dd);
        }
        return yyyy + "-" + mm + "-" + dd;
    }
    return yyyymmdd.empty() ? "-" : std::string(yyyymmdd);
}

inline std::string normalize_msi_command(std::string cmd, bool quiet) {
    std::string lower = to_lower_ascii(cmd);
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

inline bool is_blocked_token(std::string_view lower_view) {
    if (lower_view.size() < 4) return true;
    static const std::unordered_set<std::string> kBlocked = {
        "windows", "microsoft", "system", "system32", "syswow64", "program", "programs",
        "common", "files", "data", "appdata", "local", "roaming", "programdata",
        "software", "client", "server", "update", "updater", "setup", "install",
        "installer", "uninstall", "driver", "drivers", "runtime", "redistributable",
        "tool", "tools", "utility", "utilities", "application", "apps", "core",
        "service", "services", "helper", "launcher", "game", "games", "studio",
        "corporation", "corp", "inc", "llc", "ltd", "gmbh", "technologies", "group",
        "intel", "amd", "nvidia", "realtek", "google", "apple", "adobe", "valve", "steam",
        "visual", "desktop", "downloads", "documents", "pictures", "videos", "music",
        "temp", "cache", "logs", "config", "settings", "backup", "backups", "portable",
        "audio", "video", "media", "browser", "editor", "player", "viewer", "manager",
        "monitor", "plugin", "plugins", "addon", "addons", "mods", "epic", "riot",
        "ubisoft", "blizzard", "rockstar", "oracle", "mozilla", "jetbrains", "autodesk",
        "github", "electron", "chromium", "python", "java", "dotnet", "release", "content",
        "current", "default", "public", "shared"
    };
    return kBlocked.contains(std::string(lower_view));
}

inline int match_token_confidence(std::string_view candidate_name, const std::vector<std::string>& tokens) {
    std::string lower = to_lower_ascii(std::string(candidate_name));
    int best = 0;
    for (const std::string& tok : tokens) {
        if (lower == tok) return 2;
        if (tok.size() >= 6 && lower.find(tok) != std::string::npos) best = 1;
    }
    return best;
}

inline bool is_protected_path_utf8(std::string_view path_utf8) {
    std::string lower = to_lower_ascii(std::string(path_utf8));
    for (char& c : lower) {
        if (c == '/') c = '\\';
    }
    while (lower.size() > 3 && lower.back() == '\\') {
        lower.pop_back();
    }
    if (lower.size() <= 5) return true;

    std::string tail = (lower.size() >= 2 && lower[1] == ':') ? lower.substr(2) : lower;
    static const std::unordered_set<std::string> kExactProtected = {
        "\\windows", "\\program files", "\\program files (x86)",
        "\\programdata", "\\users", "\\perflogs", "\\recovery",
        "\\games", "\\tools", "\\portable", "\\apps", "\\programs"
    };
    if (kExactProtected.contains(tail)) return true;

    if (tail.rfind("\\users\\", 0) == 0) {
        size_t after_user = tail.find('\\', 7);
        if (after_user == std::string::npos) return true;
        std::string user_rel = tail.substr(after_user);
        static const std::unordered_set<std::string> kUserRoots = {
            "\\desktop", "\\documents", "\\downloads", "\\pictures", "\\videos", "\\music",
            "\\appdata", "\\appdata\\local", "\\appdata\\roaming", "\\appdata\\locallow",
            "\\appdata\\local\\programs", "\\appdata\\local\\temp",
            "\\appdata\\local\\microsoft", "\\appdata\\roaming\\microsoft",
            "\\scoop", "\\scoop\\apps", "\\onedrive"
        };
        if (kUserRoots.contains(user_rel)) return true;
    }

    static const char* kProtectedSubstrings[] = {
        "\\windows\\", "\\system32", "\\syswow64", "\\winsxs",
        "\\program files\\common files", "\\program files (x86)\\common files",
        "\\programdata\\microsoft", "\\windowsapps"
    };
    for (const char* p : kProtectedSubstrings) {
        if (lower.find(p) != std::string::npos) return true;
    }
    return false;
}

inline std::string unescape_vdf_path(std::string_view raw) {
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

inline std::string parse_vdf_value(std::string_view text, std::string_view key) {
    std::string pat;
    pat.reserve(key.size() + 2);
    pat.push_back('"');
    pat.append(key);
    pat.push_back('"');

    size_t pos = text.find(pat);
    if (pos == std::string_view::npos) return {};
    size_t q1 = text.find('"', pos + pat.size());
    if (q1 == std::string_view::npos) return {};
    size_t q2 = text.find('"', q1 + 1);
    if (q2 == std::string_view::npos) return {};
    return std::string(text.substr(q1 + 1, q2 - q1 - 1));
}

inline std::vector<WingetUpgradeInfo> parse_winget_upgrade_output(std::string_view raw) {
    std::vector<WingetUpgradeInfo> list;
    std::istringstream iss{ std::string(raw) };
    std::string line;
    size_t col_id = std::string::npos;
    size_t col_ver = std::string::npos;
    size_t col_avail = std::string::npos;
    size_t col_src = std::string::npos;
    bool in_table = false;

    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!in_table) {
            size_t p_id = line.find("Id");
            size_t p_ver = line.find("Version");
            size_t p_av = line.find("Available");
            if (p_id != std::string::npos && p_ver != std::string::npos &&
                p_av != std::string::npos && p_id < p_ver && p_ver < p_av) {
                col_id = p_id;
                col_ver = p_ver;
                col_avail = p_av;
                col_src = line.find("Source", p_av);
                in_table = true;
            }
            continue;
        }

        if (line.size() < 10) continue;
        if (line.rfind("---", 0) == 0) continue;
        if (line.find("upgrades available") != std::string::npos) break;
        if (line.size() <= col_avail) continue;

        WingetUpgradeInfo info;
        info.name = trim_copy(std::string_view(line).substr(0, std::min(col_id, line.size())));
        info.id = trim_copy(std::string_view(line).substr(col_id, std::min(col_ver - col_id, line.size() - col_id)));
        info.current_version = trim_copy(std::string_view(line).substr(col_ver, std::min(col_avail - col_ver, line.size() - col_ver)));
        if (col_src != std::string::npos && col_src > col_avail && col_src < line.size()) {
            info.available_version = trim_copy(std::string_view(line).substr(col_avail, col_src - col_avail));
        } else {
            info.available_version = trim_copy(std::string_view(line).substr(col_avail));
        }

        if (!info.id.empty() && !info.available_version.empty() && info.id.find(' ') == std::string::npos) {
            list.push_back(std::move(info));
        }
    }
    return list;
}

inline std::string sanitize_field(std::string s) {
    for (char& c : s) {
        if (c == '\t' || c == '\r' || c == '\n') c = ' ';
    }
    return s;
}

inline std::string sanitize_filename(std::string_view s) {
    std::string out;
    out.reserve(40);
    for (char c : s) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_') {
            out.push_back(c);
        } else if (c == ' ') {
            out.push_back('_');
        }
        if (out.size() >= 36) break;
    }
    return out.empty() ? "backup" : out;
}


enum class InstallerKind {
    Unknown,
    MSI,
    NSIS,
    InnoSetup,
    WiXBurn,
    InstallShield,
    Squirrel
};

struct WindowsFeatureInfo {
    std::string name;
    std::string state;
    bool enabled = false;
};

struct ProvisionedAppxInfo {
    std::string display_name;
    std::string package_name;
    std::string version;
};

struct SizeCacheEntry {
    uint64_t mtime = 0;
    uint64_t size_kb = 0;
};

inline InstallerKind detect_installer_kind(std::string_view uninstall_cmd, std::string_view binary_probe = {}) {
    std::string cmd_low = to_lower_ascii(std::string(uninstall_cmd));
    if (cmd_low.find("msiexec") != std::string::npos) {
        return InstallerKind::MSI;
    }
    if (cmd_low.find("update.exe") != std::string::npos && cmd_low.find("--uninstall") != std::string::npos) {
        return InstallerKind::Squirrel;
    }
    if (cmd_low.find("unins000.exe") != std::string::npos || cmd_low.find("unins001.exe") != std::string::npos) {
        return InstallerKind::InnoSetup;
    }
    if (cmd_low.find("installshield") != std::string::npos || cmd_low.find("-runfromtemp") != std::string::npos) {
        return InstallerKind::InstallShield;
    }
    if (cmd_low.find("package cache") != std::string::npos) {
        return InstallerKind::WiXBurn;
    }

    if (!binary_probe.empty()) {
        if (binary_probe.find("Inno Setup") != std::string_view::npos ||
            binary_probe.find("JR.Inno.Setup") != std::string_view::npos) {
            return InstallerKind::InnoSetup;
        }
        if (binary_probe.find("Nullsoft") != std::string_view::npos ||
            binary_probe.find("NSIS") != std::string_view::npos) {
            return InstallerKind::NSIS;
        }
        if (binary_probe.find("WiX Burn") != std::string_view::npos ||
            binary_probe.find("WixStdBA") != std::string_view::npos ||
            binary_probe.find(".wixburn") != std::string_view::npos) {
            return InstallerKind::WiXBurn;
        }
        if (binary_probe.find("InstallShield") != std::string_view::npos) {
            return InstallerKind::InstallShield;
        }
        if (binary_probe.find("Squirrel") != std::string_view::npos) {
            return InstallerKind::Squirrel;
        }
    }

    if (cmd_low.find("uninstall.exe") != std::string::npos || cmd_low.find("uninst.exe") != std::string::npos) {
        return InstallerKind::NSIS;
    }
    return InstallerKind::Unknown;
}

inline std::string build_silent_uninstall_command(std::string cmd, InstallerKind kind) {
    std::string lower = to_lower_ascii(cmd);
    switch (kind) {
        case InstallerKind::MSI:
            cmd = normalize_msi_command(std::move(cmd), true);
            lower = to_lower_ascii(cmd);
            if (lower.find("/norestart") == std::string::npos && lower.find("-norestart") == std::string::npos) {
                cmd += " /norestart";
            }
            return cmd;
        case InstallerKind::InnoSetup:
            if (lower.find("/verysilent") == std::string::npos && lower.find("/silent") == std::string::npos) {
                cmd += " /VERYSILENT /SUPPRESSMSGBOXES /NORESTART";
            }
            return cmd;
        case InstallerKind::NSIS:
            if (lower.find(" /s") == std::string::npos && lower.find(" -s") == std::string::npos) {
                cmd += " /S";
            }
            return cmd;
        case InstallerKind::WiXBurn:
            if (lower.find("/uninstall") == std::string::npos && lower.find("-uninstall") == std::string::npos) {
                cmd += " /uninstall";
            }
            if (lower.find("/quiet") == std::string::npos && lower.find("/q") == std::string::npos) {
                cmd += " /quiet /norestart";
            }
            return cmd;
        case InstallerKind::InstallShield:
            if (lower.find(" /s") == std::string::npos && lower.find(" -s") == std::string::npos) {
                cmd += " /s /v\"/qn\"";
            }
            return cmd;
        case InstallerKind::Squirrel:
            if (lower.find(" -s") == std::string::npos && lower.find("--silent") == std::string::npos) {
                cmd += " -s";
            }
            return cmd;
        case InstallerKind::Unknown:
            return cmd;
    }
    return cmd;
}

inline std::string build_winget_uninstall_args(std::string_view id_or_name, bool is_id, bool purge = true) {
    std::string out = "uninstall ";
    out += is_id ? "--id \"" : "--name \"";
    out.append(id_or_name);
    out += is_id ? "\" --exact" : "\"";
    out += " --silent --force --accept-source-agreements";
    if (purge) {
        out += " --purge";
    }
    return out;
}

inline std::vector<WindowsFeatureInfo> parse_dism_features_output(std::string_view raw) {
    std::vector<WindowsFeatureInfo> out;
    std::istringstream iss{ std::string(raw) };
    std::string line;
    bool in_table = false;

    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!in_table) {
            if (line.rfind("----", 0) == 0 && line.find('|') != std::string::npos) {
                in_table = true;
            }
            continue;
        }
        size_t pipe = line.find('|');
        if (pipe == std::string::npos) continue;
        std::string name = trim_copy(std::string_view(line).substr(0, pipe));
        std::string state = trim_copy(std::string_view(line).substr(pipe + 1));
        if (name.empty() || state.empty()) continue;

        WindowsFeatureInfo info;
        info.name = std::move(name);
        info.state = state;
        std::string st_low = to_lower_ascii(state);
        info.enabled = (st_low == "enabled" || st_low == "enable pending");
        out.push_back(std::move(info));
    }
    return out;
}

inline std::vector<ProvisionedAppxInfo> parse_provisioned_appx_output(std::string_view raw) {
    std::vector<ProvisionedAppxInfo> out;
    std::istringstream iss{ std::string(raw) };
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        size_t t1 = line.find('\t');
        if (t1 == std::string::npos) continue;
        size_t t2 = line.find('\t', t1 + 1);
        ProvisionedAppxInfo info;
        info.display_name = trim_copy(std::string_view(line).substr(0, t1));
        if (t2 == std::string::npos) {
            info.package_name = trim_copy(std::string_view(line).substr(t1 + 1));
        } else {
            info.package_name = trim_copy(std::string_view(line).substr(t1 + 1, t2 - t1 - 1));
            info.version = trim_copy(std::string_view(line).substr(t2 + 1));
        }
        if (!info.package_name.empty()) {
            if (info.display_name.empty()) info.display_name = info.package_name;
            out.push_back(std::move(info));
        }
    }
    return out;
}

inline std::string parse_xml_attr(std::string_view xml, std::string_view attr_name) {
    std::string pat(attr_name);
    pat += "=\"";
    size_t pos = xml.find(pat);
    if (pos == std::string_view::npos) return {};
    pos += pat.size();
    size_t end = xml.find('"', pos);
    if (end == std::string_view::npos) return {};
    return std::string(xml.substr(pos, end - pos));
}

inline std::string parse_xml_tag_value(std::string_view xml, std::string_view tag_name) {
    std::string open = "<" + std::string(tag_name) + ">";
    std::string close = "</" + std::string(tag_name) + ">";
    size_t p1 = xml.find(open);
    if (p1 == std::string_view::npos) return {};
    p1 += open.size();
    size_t p2 = xml.find(close, p1);
    if (p2 == std::string_view::npos) return {};
    return trim_copy(xml.substr(p1, p2 - p1));
}

inline bool parse_size_cache_line(std::string_view line, std::string& out_key, SizeCacheEntry& out_entry) {
    size_t t1 = line.find('\t');
    if (t1 == std::string_view::npos || t1 == 0) return false;
    size_t t2 = line.find('\t', t1 + 1);
    if (t2 == std::string_view::npos || t2 <= t1 + 1) return false;
    out_key = std::string(line.substr(0, t1));
    std::string m_str(line.substr(t1 + 1, t2 - t1 - 1));
    std::string s_str(line.substr(t2 + 1));
    if (m_str.empty() || s_str.empty()) return false;
    out_entry.mtime = std::strtoull(m_str.c_str(), nullptr, 10);
    out_entry.size_kb = std::strtoull(s_str.c_str(), nullptr, 10);
    return out_entry.size_kb > 0;
}

inline std::string format_size_cache_line(std::string_view key, const SizeCacheEntry& entry) {
    return std::string(key) + "\t" + std::to_string(entry.mtime) + "\t" + std::to_string(entry.size_kb);
}

inline std::string fnv1a_64_hex(std::string_view s) {
    uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : s) {
        h ^= static_cast<uint64_t>(c);
        h *= 1099511628211ULL;
    }
    char buf[17];
    std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(h));
    return buf;
}


inline bool is_safe_feature_name(std::string_view name) {
    if (name.empty() || name.size() > 128) return false;
    for (unsigned char c : name) {
        if (!(std::isalnum(c) || c == '-' || c == '_' || c == '.')) {
            return false;
        }
    }
    return true;
}

inline std::string escape_powershell_single_quoted(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 4);
    for (char c : s) {
        if (c == '\'') out += "''";
        else if (c != '\r' && c != '\n' && c != '\0') out.push_back(c);
    }
    return out;
}


inline float compute_batch_progress(size_t index, size_t total, float sub_fraction) {
    if (total == 0) return 1.0f;
    float clamped_sub = std::clamp(sub_fraction, 0.0f, 1.0f);
    float raw = (static_cast<float>(index) + clamped_sub) / static_cast<float>(total);
    return std::clamp(raw, 0.0f, 1.0f);
}

inline float clamp_drawer_width(float requested_w, float avail_w, float dpi_scale) {
    float min_w = std::round(310.0f * dpi_scale);
    float max_w = std::min(std::round(520.0f * dpi_scale), avail_w * 0.48f);
    if (max_w < min_w) return std::max(180.0f, max_w);
    return std::clamp(requested_w, min_w, max_w);
}


inline std::string make_unique_backup_stem(std::string_view label, std::string_view timestamp, uint32_t seq) {
    char seq_buf[16];
    std::snprintf(seq_buf, sizeof(seq_buf), "%03u", static_cast<unsigned>(seq));
    return sanitize_filename(std::string(label)) + "_" + std::string(timestamp) + "_" + seq_buf;
}


inline std::string normalize_path_key(std::string_view path_utf8) {
    std::string out = to_lower_ascii(std::string(path_utf8));
    for (char& c : out) {
        if (c == '/') c = '\\';
    }
    while (out.size() > 3 && out.back() == '\\') {
        out.pop_back();
    }
    return out;
}

inline bool is_path_owned_by_other_app(std::string_view candidate_path, const std::vector<std::string>& other_install_dirs) {
    std::string cand = normalize_path_key(candidate_path);
    if (cand.empty()) return false;
    for (const std::string& raw_other : other_install_dirs) {
        std::string other = normalize_path_key(raw_other);
        if (other.size() <= 3) continue;
        if (cand == other) return true;
        if (cand.size() > other.size() && cand.rfind(other, 0) == 0 && cand[other.size()] == '\\') return true;
        if (other.size() > cand.size() && other.rfind(cand, 0) == 0 && other[cand.size()] == '\\') return true;
    }
    return false;
}

inline int match_leftover_confidence(std::string_view candidate_name, const std::vector<std::string>& tokens) {
    std::string lower = to_lower_ascii(std::string(candidate_name));
    if (lower.size() > 4 && lower.ends_with(".lnk")) {
        lower.resize(lower.size() - 4);
    }

    auto is_sep = [](char c) {
        return !std::isalnum(static_cast<unsigned char>(c));
    };

    int best = 0;
    for (const std::string& tok : tokens) {
        if (lower == tok) return 2;
        if (tok.size() < 6) continue;

        size_t pos = 0;
        while ((pos = lower.find(tok, pos)) != std::string::npos) {
            bool left_ok = (pos == 0) || is_sep(lower[pos - 1]) ||
                           (pos < candidate_name.size() && std::isupper(static_cast<unsigned char>(candidate_name[pos])) &&
                            std::islower(static_cast<unsigned char>(candidate_name[pos - 1])));
            size_t end = pos + tok.size();
            bool right_ok = (end == lower.size()) || is_sep(lower[end]) ||
                            (end < candidate_name.size() && std::isupper(static_cast<unsigned char>(candidate_name[end])));
            if (left_ok && right_ok) {
                best = 1;
                break;
            }
            pos += 1;
        }
    }
    return best;
}

inline std::vector<std::string> build_app_search_tokens(std::string_view app_name, std::string_view install_leaf) {
    std::vector<std::string> tokens;
    std::unordered_set<std::string> seen;

    auto add_token = [&](std::string_view raw) {
        std::string cleaned;
        cleaned.reserve(raw.size());
        for (char c : raw) {
            if (std::isalnum(static_cast<unsigned char>(c)) || c == ' ' || c == '-' || c == '_') {
                cleaned.push_back(c);
            }
        }
        std::string lower = to_lower_ascii(trim_copy(cleaned));
        if (!is_blocked_token(lower) && seen.insert(lower).second) {
            tokens.push_back(lower);
        }
    };

    std::string base_name(app_name);
    size_t paren = base_name.find('(');
    if (paren != std::string::npos && paren >= 4) {
        base_name = trim_copy(std::string_view(base_name).substr(0, paren));
    }
    add_token(base_name);

    std::string compact;
    compact.reserve(base_name.size());
    for (char c : base_name) {
        if (std::isalnum(static_cast<unsigned char>(c))) {
            compact.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        }
    }
    if (compact.size() >= 6 && !is_blocked_token(compact) && seen.insert(compact).second) {
        tokens.push_back(compact);
    }

    if (!install_leaf.empty()) {
        add_token(install_leaf);
    }

    return tokens;
}


inline bool is_safe_reg_cleaner_target(std::string_view file_path) {
    if (file_path.size() < 6) return false;
    char drv = static_cast<char>(std::toupper(static_cast<unsigned char>(file_path[0])));
    if (drv < 'A' || drv > 'Z' || file_path[1] != ':' || (file_path[2] != '\\' && file_path[2] != '/')) {
        return false;
    }
    if (is_protected_path_utf8(file_path)) return false;

    std::string low = normalize_path_key(file_path);
    static const char* kUnsafeSubstrings[] = {
        "\\windows\\", "\\system32\\", "\\syswow64\\", "\\winsxs\\",
        "\\windowsapps\\", "\\programdata\\microsoft\\", "\\common files\\microsoft shared\\"
    };
    for (const char* s : kUnsafeSubstrings) {
        if (low.find(s) != std::string::npos) return false;
    }
    return true;
}

inline std::string extract_registry_file_target(std::string_view raw_value) {
    std::string s = trim_copy(raw_value);
    if (s.empty()) return {};

    // Strip MuiCache suffixes (e.g. "C:\App\foo.exe.FriendlyAppName" or ".ApplicationCompany")
    auto strip_suffix_ci = [](std::string& target, std::string_view suffix) {
        if (target.size() > suffix.size()) {
            std::string tail = to_lower_ascii(target.substr(target.size() - suffix.size()));
            if (tail == suffix) {
                target.resize(target.size() - suffix.size());
            }
        }
    };
    strip_suffix_ci(s, ".friendlyappname");
    strip_suffix_ci(s, ".applicationcompany");

    // Unquote if wrapped in quotes
    if (!s.empty() && s.front() == '"') {
        size_t close_q = s.find('"', 1);
        if (close_q != std::string::npos) {
            s = s.substr(1, close_q - 1);
        } else {
            s.erase(s.begin());
        }
    }

    // Strip trailing icon index (e.g. ",0" or ",-101")
    size_t comma = s.rfind(',');
    if (comma != std::string::npos && comma + 1 < s.size()) {
        std::string idx_part = trim_copy(std::string_view(s).substr(comma + 1));
        if (!idx_part.empty() && (idx_part[0] == '-' || std::isdigit(static_cast<unsigned char>(idx_part[0])))) {
            s.resize(comma);
        }
    }

    s = trim_copy(s);
    if (s.size() < 6) return {};
    if (s[1] != ':' || (s[2] != '\\' && s[2] != '/')) return {};
    if (s.find('%') != std::string::npos) return {}; // Skip unexpanded env vars

    // Reject system/host binaries
    std::string low = to_lower_ascii(s);
    if (low.find("msiexec.exe") != std::string::npos ||
        low.find("rundll32.exe") != std::string::npos ||
        low.find("cmd.exe") != std::string::npos ||
        low.find("powershell.exe") != std::string::npos) {
        return {};
    }

    return s;
}


inline std::string format_version_display(std::string_view ver) {
    std::string trimmed = trim_copy(ver);
    if (trimmed.empty()) return {};
    if (trimmed[0] == 'v' || trimmed[0] == 'V') return trimmed;
    return "v" + trimmed;
}

inline std::string extract_exe_path_utf8(std::string_view raw, bool reject_system_hosts) {
    std::string s = trim_copy(raw);
    if (s.empty()) return {};

    // Strip trailing icon index (e.g. ",0" or ",-101")
    size_t comma = s.rfind(',');
    if (comma != std::string::npos && comma + 1 < s.size()) {
        std::string idx_part = trim_copy(std::string_view(s).substr(comma + 1));
        if (!idx_part.empty() && (idx_part[0] == '-' || std::isdigit(static_cast<unsigned char>(idx_part[0])))) {
            s.resize(comma);
            s = trim_copy(s);
        }
    }

    std::string path;
    if (!s.empty() && s.front() == '"') {
        size_t q = s.find('"', 1);
        if (q != std::string::npos) {
            path = s.substr(1, q - 1);
        } else {
            path = s.substr(1);
        }
    } else {
        std::string lower = to_lower_ascii(s);
        size_t exe = lower.find(".exe");
        if (exe != std::string::npos) {
            path = s.substr(0, exe + 4);
        }
    }

    path = trim_copy(path);
    if (path.empty()) return {};

    if (reject_system_hosts) {
        std::string low = to_lower_ascii(path);
        if (low.find("msiexec.exe") != std::string::npos ||
            low.find("cmd.exe") != std::string::npos ||
            low.find("powershell.exe") != std::string::npos ||
            low.find("rundll32.exe") != std::string::npos) {
            return {};
        }
    }
    return path;
}

inline std::string quote_unquoted_exe_command(std::string_view cmd) {
    std::string s = trim_copy(cmd);
    if (s.empty() || s.front() == '"') return s;

    std::string lower = to_lower_ascii(s);
    size_t exe_pos = lower.find(".exe");
    if (exe_pos == std::string::npos) return s;

    size_t end_exe = exe_pos + 4;
    if (end_exe < s.size() && s[end_exe] != ' ' && s[end_exe] != '\t') {
        return s;
    }

    std::string exe_part = s.substr(0, end_exe);
    if (exe_part.find(' ') == std::string::npos) return s;

    std::string rest = (end_exe < s.size()) ? s.substr(end_exe) : std::string{};
    return "\"" + exe_part + "\"" + rest;
}

inline bool compare_optional_size_kb(uint64_t a, uint64_t b, bool asc) {
    if (a == 0 && b == 0) return false;
    if (a == 0) return false;
    if (b == 0) return true;
    return asc ? (a < b) : (a > b);
}

inline bool compare_optional_date(std::string_view a, std::string_view b, bool asc) {
    bool a_missing = (a.empty() || a == "-");
    bool b_missing = (b.empty() || b == "-");
    if (a_missing && b_missing) return false;
    if (a_missing) return false;
    if (b_missing) return true;
    int cmp = a.compare(b);
    return asc ? (cmp < 0) : (cmp > 0);
}

inline void clamp_window_rect_to_work_area(
    int x, int y, int w, int h,
    int work_l, int work_t, int work_r, int work_b,
    int min_w, int min_h,
    int& out_x, int& out_y, int& out_w, int& out_h
) {
    int work_w = std::max(1, work_r - work_l);
    int work_h = std::max(1, work_b - work_t);
    out_w = std::clamp(w, std::min(min_w, work_w), work_w);
    out_h = std::clamp(h, std::min(min_h, work_h), work_h);
    out_x = std::clamp(x, work_l, work_r - out_w);
    out_y = std::clamp(y, work_t, work_b - out_h);
}


inline bool is_store_framework_package(std::string_view package_full_name) {
    static const char* kFrameworkPrefixes[] = {
        "Microsoft.VCLibs",
        "Microsoft.NET.Native",
        "Microsoft.UI.Xaml",
        "Microsoft.WindowsAppRuntime",
        "Microsoft.DirectXRuntime",
        "Microsoft.Services.Store.Engagement",
        "Microsoft.Advertising",
        "Microsoft.LanguageExperiencePack",
        "Microsoft.WinJS",
        "Microsoft.WebMediaExtensions",
        "Microsoft.HEIFImageExtension",
        "Microsoft.VP9VideoExtensions",
        "Microsoft.WebpImageExtension",
        "Microsoft.RawImageExtension"
    };
    for (const char* prefix : kFrameworkPrefixes) {
        if (package_full_name.find(prefix) != std::string_view::npos) {
            return true;
        }
    }
    return false;
}

} // namespace ub
