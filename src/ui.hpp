#pragma once

#include "anim.hpp"
#include "icon_cache.hpp"
#include "leftover_scanner.hpp"
#include "power_tools.hpp"
#include "settings.hpp"
#include "size_scanner.hpp"
#include "system_tools.hpp"
#include "types.hpp"
#include "updater.hpp"

#include <atomic>
#include <deque>
#include <future>
#include <string>
#include <unordered_map>
#include <vector>

namespace ub {

enum class WorkspaceTab {
    Apps,
    Startup,
    Extensions,
    Snapshots,
    Features,
    JunkSweep,
    History
};

class AppUI {
public:
    AppUI();
    ~AppUI();

    void set_window_handle(HWND hwnd) { hwnd_ = hwnd; }
    void set_icon_cache(IconCache* icons) { icons_ = icons; }
    void set_fonts(ImFont* bold, ImFont* title) { font_bold_ = bold; font_title_ = title; }
    void load_initial_settings(const AppSettings& s);
    const AppSettings& settings() const { return settings_; }
    void handle_dropped_file(const std::wstring& path);

    void apply_theme(float dpi_scale);
    bool render(float dt);
    bool should_quit() const { return should_quit_; }

private:
    enum class PendingActionKind {
        None,
        Uninstall,
        QuietUninstall,
        ForceRemove,
        WingetUninstall
    };

    void persist_settings();
    void refresh_apps_async();
    void refresh_startup_async();
    void refresh_extensions_async();
    void refresh_features_async();
    void refresh_history();
    void start_junk_scan();
    void start_winget_check();
    void start_snapshot_capture(bool is_compare);
    void check_updates_async(bool user_initiated);
    void start_update_download();
    void poll_async_tasks();
    void poll_hunter_mode();
    void apply_target_to_selection(const HunterTarget& tgt, const char* source_label);
    void select_app_id(const std::string& id);
    void rebuild_filtered_indices();
    void handle_shortcuts();

    void toggle_app_protected(InstalledApp& app);
    void sync_note_buffer(const std::string& app_id);
    void request_uninstall(const InstalledApp& app, bool quiet);
    void request_winget_uninstall(const InstalledApp& app);
    void request_force_remove(const InstalledApp& app);
    void execute_uninstall(const InstalledApp& app, bool quiet);
    void execute_winget_uninstall(const InstalledApp& app);
    void start_winget_upgrade(const InstalledApp& app);
    void start_batch_uninstall();
    void start_leftover_scan(const InstalledApp& app, bool include_uninstall_key);
    void start_batch_leftover_scan(const std::vector<InstalledApp>& apps);
    void start_signature_check(const InstalledApp& app);
    void push_toast(const std::string& msg, const ImVec4& accent);
    int count_batch_selected() const;

    float sc(float px) const { return std::round(px * dpi_scale_); }
    ImVec4 accent_color() const;
    ImVec4 accent_hover_color() const;
    void start_async_cleanup(std::vector<LeftoverItem> items, std::string action_label, std::string target_label, bool from_modal);
    void start_async_junk_cleanup();

    void draw_top_bar(float dt);
    bool draw_workspace_bar(float dt);
    void draw_hunter_banner();
    void draw_update_banner(float dt);
    bool draw_filter_bar(float dt);
    void draw_app_table(float dt, float drawer_width, float bottom_reserve);
    void draw_details_drawer(float drawer_width, float full_drawer_width, float bottom_reserve);
    void draw_batch_bar(float batch_bar_height);
    void draw_startup_view(float bottom_reserve);
    void draw_extensions_view(float bottom_reserve);
    void draw_snapshots_view(float bottom_reserve);
    void draw_features_view(float bottom_reserve);
    void draw_junk_view(float dt, float bottom_reserve);
    void draw_history_view(float bottom_reserve);
    void draw_status_bar();

    void draw_proc_blocker_modal();
    void draw_reboot_queue_modal();
    void draw_leftover_modal(float dt);
    void draw_settings_modal();
    void draw_about_modal();
    void draw_toasts(float dt);

    HWND hwnd_ = nullptr;
    IconCache* icons_ = nullptr;
    ImFont* font_bold_ = nullptr;
    ImFont* font_title_ = nullptr;
    float dpi_scale_ = 1.0f;
    AppSettings settings_;
    bool is_admin_ = false;

    WorkspaceTab workspace_ = WorkspaceTab::Apps;

    std::vector<InstalledApp> apps_;
    std::vector<int> filtered_indices_;
    std::vector<char> available_drives_;
    char drive_filter_ = 0;
    std::string selected_id_;
    std::string last_selected_id_;
    InstalledApp hunter_portable_app_;
    bool has_hunter_portable_ = false;
    bool scroll_to_selected_ = false;

    char search_buf_[128]{};
    bool focus_search_ = false;
    char leftover_filter_buf_[128]{};
    char note_buf_[256]{};
    std::string note_synced_id_;
    char custom_dir_buf_[260]{};

    AppFilter filter_ = AppFilter::All;
    SortColumn sort_col_ = SortColumn::Name;
    bool sort_asc_ = true;

    std::future<std::vector<InstalledApp>> refresh_future_;
    SizeScanner size_scanner_;
    bool is_refreshing_ = false;

    // Startup Manager state
    std::vector<StartupItem> startup_items_;
    std::future<std::vector<StartupItem>> startup_future_;
    bool is_scanning_startup_ = false;
    bool startup_loaded_ = false;

    // Browser Extensions state
    std::vector<BrowserExtension> extensions_;
    std::future<std::vector<BrowserExtension>> ext_future_;
    bool is_scanning_ext_ = false;
    bool ext_loaded_ = false;

    // Pre/Post Install Snapshot state
    SystemSnapshot baseline_snap_;
    std::vector<LeftoverItem> snap_diff_items_;
    std::future<SystemSnapshot> snap_future_;
    bool is_capturing_snap_ = false;
    bool snap_is_compare_ = false;
    RealtimeInstallTracer live_tracer_;

    // Windows Optional Features & Provisioned AppX state
    std::vector<WindowsFeatureInfo> win_features_;
    std::vector<ProvisionedAppxInfo> prov_appx_;
    std::future<FeaturesScanResult> features_future_;
    bool is_scanning_features_ = false;
    bool features_loaded_ = false;
    int features_subtab_ = 0;
    std::future<std::pair<bool, std::string>> feature_op_future_;
    bool is_running_feature_op_ = false;
    std::string feature_op_label_;

    // WinGet upgrades state
    std::future<WingetCheckResult> winget_future_;
    bool is_checking_winget_ = false;
    int winget_updates_found_ = 0;

    // Junk Sweeper state
    JunkScanProgress junk_progress_;
    std::future<std::vector<JunkItem>> junk_future_;
    std::vector<JunkItem> junk_items_;
    bool is_scanning_junk_ = false;
    float junk_bar_anim_ = 0.0f;

    // History state
    std::vector<HistoryEntry> history_;

    // Process blocker state
    bool proc_blocker_open_ = false;
    InstalledApp pending_action_app_;
    PendingActionKind pending_action_kind_ = PendingActionKind::None;
    std::vector<RunningProcInfo> blocking_procs_;

    // Delete-on-reboot modal state
    bool reboot_modal_open_ = false;
    std::vector<std::string> locked_delete_paths_;

    // Hunter mode state
    bool hunter_active_ = false;
    bool hunter_prev_lbtn_ = false;

    // Digital signature cache & async verifier
    std::unordered_map<std::string, SignatureInfo> sig_cache_;
    std::string sig_checking_id_;
    std::future<SignatureInfo> sig_future_;

    HANDLE active_uninstall_proc_ = nullptr;
    InstalledApp active_uninstall_app_;
    std::deque<InstalledApp> batch_queue_;
    std::vector<InstalledApp> batch_completed_apps_;
    bool batch_running_ = false;

    ScanProgress scan_progress_;
    std::future<std::vector<LeftoverItem>> scan_future_;
    bool is_scanning_leftovers_ = false;
    bool leftover_modal_open_ = false;
    bool settings_modal_open_ = false;
    bool about_modal_open_ = false;
    InstalledApp scan_target_app_;
    std::vector<LeftoverItem> leftovers_;

    // Async deletion state (keeps UI responsive during large folder / registry cleanups)
    std::future<CleanReport> clean_future_;
    bool is_cleaning_items_ = false;
    bool clean_from_modal_ = false;
    bool clean_is_junk_ = false;
    std::string clean_action_label_;
    std::string clean_target_label_;

    std::future<UpdateInfo> update_check_future_;
    bool is_checking_updates_ = false;
    bool update_check_manual_ = false;
    UpdateInfo update_info_;
    bool update_banner_dismissed_ = false;

    UpdateDownloadProgress update_dl_progress_;
    std::future<UpdateApplyResult> update_dl_future_;
    bool is_downloading_update_ = false;
    bool should_quit_ = false;

    // Springs & smooth animation states
    SpringFloat drawer_spring_;
    float drawer_content_alpha_ = 1.0f;
    float drawer_user_width_ = 395.0f;
    float splitter_hover_ = 0.0f;
    SpringFloat batch_bar_spring_;
    SpringFloat update_banner_spring_;

    SpringFloat ws_pill_x_;
    SpringFloat ws_pill_w_;
    bool ws_pill_initialized_ = false;

    SpringFloat tab_pill_x_;
    SpringFloat tab_pill_w_;
    bool tab_pill_initialized_ = false;

    SpringFloat drv_pill_x_;
    SpringFloat drv_pill_w_;
    bool drv_pill_initialized_ = false;

    float title_btn_hover_[3] = { 0.0f, 0.0f, 0.0f };
    float scan_bar_anim_ = 0.0f;
    float update_bar_anim_ = 0.0f;
    float shimmer_time_ = 0.0f;
    std::unordered_map<std::string, float> row_hover_anim_;
    float top_btn_hover_[5] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    float ws_tab_hover_[7] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    std::vector<Toast> toasts_;

    uint64_t shown_size_kb_ = 0;
};

} // namespace ub
