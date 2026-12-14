#pragma once

#include "anim.hpp"
#include "icon_cache.hpp"
#include "leftover_scanner.hpp"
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

namespace sb {

enum class WorkspaceTab {
    Apps,
    Startup,
    JunkSweep,
    History
};

class AppUI {
public:
    AppUI();
    ~AppUI();

    void set_window_handle(HWND hwnd) { hwnd_ = hwnd; }
    void set_icon_cache(IconCache* icons) { icons_ = icons; }
    void load_initial_settings(const AppSettings& s);
    const AppSettings& settings() const { return settings_; }

    void apply_theme(float dpi_scale);
    bool render(float dt);
    bool should_quit() const { return should_quit_; }

private:
    enum class PendingActionKind {
        None,
        Uninstall,
        QuietUninstall,
        ForceRemove
    };

    void persist_settings();
    void refresh_apps_async();
    void refresh_startup_async();
    void refresh_history();
    void start_junk_scan();
    void check_updates_async(bool user_initiated);
    void start_update_download();
    void poll_async_tasks();
    void poll_hunter_mode();
    void rebuild_filtered_indices();
    void handle_shortcuts();

    void request_uninstall(const InstalledApp& app, bool quiet);
    void request_force_remove(const InstalledApp& app);
    void execute_uninstall(const InstalledApp& app, bool quiet);
    void start_batch_uninstall();
    void start_leftover_scan(const InstalledApp& app, bool include_uninstall_key);
    void start_signature_check(const InstalledApp& app);
    void push_toast(const std::string& msg, const ImVec4& accent);
    int count_batch_selected() const;

    ImVec4 accent_color() const;
    ImVec4 accent_hover_color() const;

    void draw_top_bar();
    void draw_workspace_bar();
    void draw_hunter_banner();
    void draw_update_banner(float dt);
    bool draw_filter_bar(float dt);
    void draw_app_table(float dt, float drawer_width, float bottom_reserve);
    void draw_details_drawer(float drawer_width, float bottom_reserve);
    void draw_batch_bar(float batch_bar_height);
    void draw_startup_view(float bottom_reserve);
    void draw_junk_view(float dt, float bottom_reserve);
    void draw_history_view(float bottom_reserve);
    void draw_status_bar();

    void draw_proc_blocker_modal();
    void draw_leftover_modal(float dt);
    void draw_settings_modal();
    void draw_about_modal();
    void draw_toasts(float dt);

    HWND hwnd_ = nullptr;
    IconCache* icons_ = nullptr;
    float dpi_scale_ = 1.0f;
    AppSettings settings_;
    bool is_admin_ = false;

    WorkspaceTab workspace_ = WorkspaceTab::Apps;

    std::vector<InstalledApp> apps_;
    std::vector<int> filtered_indices_;
    std::string selected_id_;
    InstalledApp hunter_portable_app_;
    bool has_hunter_portable_ = false;

    char search_buf_[128]{};
    bool focus_search_ = false;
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

    // Junk Sweeper state
    JunkScanProgress junk_progress_;
    std::future<std::vector<JunkItem>> junk_future_;
    std::vector<JunkItem> junk_items_;
    bool is_scanning_junk_ = false;
    bool junk_scanned_once_ = false;
    float junk_bar_anim_ = 0.0f;

    // History state
    std::vector<HistoryEntry> history_;

    // Process blocker state
    bool proc_blocker_open_ = false;
    InstalledApp pending_action_app_;
    PendingActionKind pending_action_kind_ = PendingActionKind::None;
    std::vector<RunningProcInfo> blocking_procs_;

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
    bool batch_running_ = false;

    ScanProgress scan_progress_;
    std::future<std::vector<LeftoverItem>> scan_future_;
    bool is_scanning_leftovers_ = false;
    bool leftover_modal_open_ = false;
    bool settings_modal_open_ = false;
    bool about_modal_open_ = false;
    InstalledApp scan_target_app_;
    std::vector<LeftoverItem> leftovers_;

    std::future<UpdateInfo> update_check_future_;
    bool is_checking_updates_ = false;
    bool update_check_manual_ = false;
    UpdateInfo update_info_;
    bool update_banner_dismissed_ = false;

    UpdateDownloadProgress update_dl_progress_;
    std::future<UpdateApplyResult> update_dl_future_;
    bool is_downloading_update_ = false;
    bool should_quit_ = false;

    SpringFloat drawer_spring_;
    SpringFloat batch_bar_spring_;
    SpringFloat update_banner_spring_;
    SpringFloat tab_pill_x_;
    SpringFloat tab_pill_w_;
    bool tab_pill_initialized_ = false;

    float scan_bar_anim_ = 0.0f;
    float update_bar_anim_ = 0.0f;
    float shimmer_time_ = 0.0f;
    std::unordered_map<std::string, float> row_hover_anim_;
    std::vector<Toast> toasts_;

    uint64_t shown_size_kb_ = 0;
    uint64_t max_shown_size_kb_ = 1;
    int orphan_count_ = 0;
    int store_count_ = 0;
    int game_count_ = 0;
};

} // namespace sb
