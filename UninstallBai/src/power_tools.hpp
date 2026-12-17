#pragma once

#include "system_tools.hpp"
#include "types.hpp"

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>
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


// Windows Optional Features & Provisioned AppX packages
struct FeaturesScanResult {
    std::vector<WindowsFeatureInfo> features;
    std::vector<ProvisionedAppxInfo> provisioned_appx;
    std::string error;
};

FeaturesScanResult scan_windows_features_and_appx();
bool set_windows_feature_enabled(const std::string& feature_name, bool enable, std::string& out_error);
bool remove_provisioned_appx(const std::string& package_name, std::string& out_error);

// Real-time Install Tracer (Snapshots v2: ReadDirectoryChangesW + RegNotifyChangeKeyValue)
class RealtimeInstallTracer {
public:
    RealtimeInstallTracer() = default;
    ~RealtimeInstallTracer();

    RealtimeInstallTracer(const RealtimeInstallTracer&) = delete;
    RealtimeInstallTracer& operator=(const RealtimeInstallTracer&) = delete;

    bool start();
    void stop();
    bool is_running() const { return running_.load(std::memory_order_acquire); }
    bool poll_new_items(std::vector<LeftoverItem>& out);

private:
    void watch_dir_loop(std::wstring root_dir, std::string label);
    void watch_reg_loop(HKEY root, std::wstring subkey, REGSAM view, std::string label);

    std::atomic<bool> running_{false};
    HANDLE stop_event_ = nullptr;
    std::vector<std::thread> threads_;
    std::mutex mutex_;
    std::unordered_set<std::string> seen_;
    std::vector<LeftoverItem> pending_;
};

} // namespace ub
