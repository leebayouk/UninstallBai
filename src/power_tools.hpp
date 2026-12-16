#pragma once

#include "system_tools.hpp"
#include "types.hpp"

#include <string>
#include <vector>

namespace ub {

// Delete-on-reboot fallback for locked files/folders
int queue_delete_on_reboot(const std::vector<std::string>& paths);

// Browser Extensions (Brave, Chrome, Edge, Opera, Vivaldi, Firefox)
std::vector<BrowserExtension> scan_browser_extensions();
bool remove_browser_extension(const BrowserExtension& ext, bool use_recycle_bin);

// Pre/Post Install Snapshot diff tracer
SystemSnapshot capture_system_snapshot();
std::vector<LeftoverItem> diff_system_snapshots(const SystemSnapshot& before, const SystemSnapshot& after);

// WinGet fallback & outdated app check
WingetCheckResult check_winget_updates();
bool launch_winget_uninstall(const InstalledApp& app, HANDLE* out_process = nullptr);
bool launch_winget_upgrade(const std::string& winget_id, HANDLE* out_process = nullptr);

// Drag-and-drop resolver (.exe, .lnk, or directory)
HunterTarget resolve_dropped_path(const std::wstring& dropped_path);

// Headless CLI mode (--list, --json, --export <path>, --help)
// Returns true if CLI flags were handled and GUI should not start.
bool try_run_cli(int& out_exit_code);

} // namespace ub
