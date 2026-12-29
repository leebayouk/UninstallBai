#pragma once

#include "logic.hpp"
#include <Windows.h>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

namespace ub {

enum class RegHive {
    HKLM_64,
    HKLM_32,
    HKCU,
    StoreAppX,
    GameLauncher,
    PackageManager,
    Portable
};

struct InstalledApp {
    std::string id;
    std::string name;
    std::string version;
    std::string publisher;
    std::string install_date;
    std::string install_location;
    std::string uninstall_string;
    std::string quiet_uninstall_string;
    std::string display_icon;
    std::string reg_subkey;
    std::string appx_package_full_name;
    std::string winget_id;
    std::string available_version;
    std::string formatted_date;
    std::string formatted_size;
    std::string name_lower;
    std::string publisher_lower;
    RegHive hive = RegHive::HKLM_64;
    uint64_t estimated_size_kb = 0;
    char drive_letter = 0;
    bool is_system_component = false;
    bool is_windows_installer = false;
    bool is_orphan = false;
    bool is_protected = false;
    bool selected_batch = false;
    bool size_from_disk = false;

    std::string hive_label() const {
        switch (hive) {
            case RegHive::HKLM_64:      return "64-bit";
            case RegHive::HKLM_32:      return "32-bit";
            case RegHive::HKCU:         return "User";
            case RegHive::StoreAppX:    return "Store";
            case RegHive::GameLauncher:   return "Game";
            case RegHive::PackageManager: return "PkgMgr";
            case RegHive::Portable:       return "Portable";
        }
        return "Unknown";
    }

    std::string full_reg_path() const {
        switch (hive) {
            case RegHive::HKLM_64:
                return "HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" + reg_subkey;
            case RegHive::HKLM_32:
                return "HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" + reg_subkey;
            case RegHive::HKCU:
                return "HKEY_CURRENT_USER\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" + reg_subkey;
            case RegHive::StoreAppX:
                return "AppX: " + appx_package_full_name;
            case RegHive::GameLauncher:
                return "Launcher: " + reg_subkey;
            case RegHive::PackageManager:
                return "Package: " + reg_subkey;
            case RegHive::Portable:
                return "Portable: " + install_location;
        }
        return reg_subkey;
    }
};

enum class LeftoverKind {
    Directory,
    File,
    RegistryKey,
    Service,
    ScheduledTask
};

enum class LeftoverConfidence {
    High,
    Medium,
    Low
};

struct LeftoverItem {
    LeftoverKind kind = LeftoverKind::Directory;
    LeftoverConfidence confidence = LeftoverConfidence::Medium;
    std::string path;
    std::string detail;
    HKEY reg_root = nullptr;
    REGSAM reg_view = 0;
    uint64_t size_bytes = 0;
    bool selected = true;
};

enum class AppFilter {
    All,
    Games,
    Store,
    PkgMgr,
    Portable,
    Large,
    Orphans,
    System
};

enum class SortColumn {
    Name,
    Publisher,
    Size,
    Date
};

struct CleanReport {
    int deleted_count = 0;
    int failed_count = 0;
    uint64_t freed_bytes = 0;
    std::string backup_reg_path;
    std::vector<std::string> failed_file_paths;
    std::vector<std::string> errors;
};

struct RunningProcInfo {
    DWORD pid = 0;
    std::string name;
    std::string exe_path;
};

struct SignatureInfo {
    bool checked = false;
    bool valid = false;
    std::string status;
    std::string signer;
};

enum class StartupSource {
    HKCU_Run,
    HKLM_Run64,
    HKLM_Run32,
    UserFolder,
    CommonFolder
};

struct StartupItem {
    std::string id;
    std::string name;
    std::string command;
    std::string location_label;
    std::string file_path;
    StartupSource source = StartupSource::HKCU_Run;
    bool enabled = true;
};

enum class JunkKind {
    EmptyDirectory,
    DeadShortcut,
    BrokenRegKey,
    BrokenRegValue
};

struct JunkItem {
    JunkKind kind = JunkKind::EmptyDirectory;
    std::string path;
    std::string detail;
    bool selected = true;
    HKEY reg_root = nullptr;
    REGSAM reg_view = 0;
    std::string reg_subkey;
    std::string reg_value_name;
};

struct HistoryEntry {
    std::string timestamp;
    std::string action;
    std::string target;
    uint64_t freed_bytes = 0;
    std::string backup_path;
};

struct BrowserExtension {
    std::string id;
    std::string browser;
    std::string profile;
    std::string name;
    std::string version;
    std::string path;
    bool is_directory = true;
};

struct SystemSnapshot {
    bool valid = false;
    std::string timestamp;
    std::unordered_set<std::string> fs_entries;     // lowercase full path
    std::unordered_set<std::string> reg_entries;    // "<hive_tag>|<subkey>" lowercase
    std::vector<std::pair<std::string, bool>> fs_display; // (original path, is_dir)
    std::vector<LeftoverItem> reg_items;            // full metadata for lookup
};

} // namespace ub
