#pragma once

#include "types.hpp"

#include <atomic>
#include <string>
#include <vector>

namespace sb {

// UAC Elevation
bool is_process_elevated();
bool relaunch_as_admin();

// Running-process blocker & killer
std::vector<RunningProcInfo> find_running_processes_in_dir(const std::string& install_dir);
int kill_processes(const std::vector<DWORD>& pids);

// Authenticode Digital Signature check
SignatureInfo verify_app_signature(const InstalledApp& app);

// Hunter / Target Mode
struct HunterTarget {
    bool valid = false;
    DWORD pid = 0;
    std::string window_title;
    std::string exe_path;
    std::string install_dir;
    std::string exe_name;
};
HunterTarget resolve_window_at_cursor();

// Startup Manager
std::vector<StartupItem> scan_startup_items();
bool set_startup_item_enabled(StartupItem& item, bool enabled);
bool delete_startup_item(const StartupItem& item);

// Empty-folder & Dead-shortcut Junk Sweeper
struct JunkScanProgress {
    std::atomic<float> fraction{0.0f};
    std::atomic<bool> cancel{false};
    std::atomic<int> found_count{0};
};
std::vector<JunkItem> scan_junk_items(JunkScanProgress& progress);
CleanReport delete_junk_items(const std::vector<JunkItem>& items, bool use_recycle_bin);

} // namespace sb
