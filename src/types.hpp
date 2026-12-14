#pragma once

#include <Windows.h>
#include <cstdint>
#include <string>
#include <vector>

namespace sb {

enum class RegHive {
    HKLM_64,
    HKLM_32,
    HKCU,
    StoreAppX,
    GameLauncher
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
    RegHive hive = RegHive::HKLM_64;
    uint64_t estimated_size_kb = 0;
    bool is_system_component = false;
    bool is_windows_installer = false;
    bool is_orphan = false;
    bool selected_batch = false;
    bool size_from_disk = false;

    std::string hive_label() const {
        switch (hive) {
            case RegHive::HKLM_64:      return "64-bit";
            case RegHive::HKLM_32:      return "32-bit";
            case RegHive::HKCU:         return "User";
            case RegHive::StoreAppX:    return "Store";
            case RegHive::GameLauncher: return "Game";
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

struct LeftoverItem {
    LeftoverKind kind = LeftoverKind::Directory;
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
    DeadShortcut
};

struct JunkItem {
    JunkKind kind = JunkKind::EmptyDirectory;
    std::string path;
    std::string detail;
    bool selected = true;
};

struct HistoryEntry {
    std::string timestamp;
    std::string action;
    std::string target;
    uint64_t freed_bytes = 0;
    std::string backup_path;
};

} // namespace sb
