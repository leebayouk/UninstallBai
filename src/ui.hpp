#pragma once

#include "anim.hpp"
#include "icon_cache.hpp"
#include "leftover_scanner.hpp"
#include "size_scanner.hpp"
#include "types.hpp"
#include "updater.hpp"

#include <atomic>
#include <deque>
#include <future>
#include <string>
#include <unordered_map>
#include <vector>

namespace sb {

class AppUI {
public:
    AppUI();
    ~AppUI();

    void set_icon_cache(IconCache* icons) { icons_ = icons; }
    void apply_theme(float dpi_scale);
    bool render(float dt);
    bool should_quit() const { return should_quit_; }

private:
    void refresh_apps_async();
    void check_updates_async(bool user_initiated);
    void start_update_download();
    void poll_async_tasks();
    void rebuild_filtered_indices();
    void handle_shortcuts();
    void start_uninstall(const InstalledApp& app, bool quiet);
    void start_batch_uninstall();
    void start_leftover_scan(const InstalledApp& app, bool include_uninstall_key);
    void push_toast(const std::string& msg, const ImVec4& accent);
    int count_batch_selected() const;

    void draw_top_bar();
    void draw_update_banner(float dt);
    bool draw_filter_bar(float dt);
    void draw_app_table(float dt, float drawer_width, float bottom_reserve);
    void draw_details_drawer(float drawer_width, float bottom_reserve);
    void draw_batch_bar(float batch_bar_height);
    void draw_status_bar();
    void draw_leftover_modal(float dt);
    void draw_about_modal();
    void draw_toasts(float dt);

    IconCache* icons_ = nullptr;
    std::vector<InstalledApp> apps_;
    std::vector<int> filtered_indices_;
    std::string selected_id_;

    char search_buf_[128]{};
    bool focus_search_ = false;
    AppFilter filter_ = AppFilter::All;
    SortColumn sort_col_ = SortColumn::Name;
    bool sort_asc_ = true;

    std::future<std::vector<InstalledApp>> refresh_future_;
    SizeScanner size_scanner_;
    bool is_refreshing_ = false;

    HANDLE active_uninstall_proc_ = nullptr;
    InstalledApp active_uninstall_app_;
    std::deque<InstalledApp> batch_queue_;
    bool batch_running_ = false;

    ScanProgress scan_progress_;
    std::future<std::vector<LeftoverItem>> scan_future_;
    bool is_scanning_leftovers_ = false;
    bool leftover_modal_open_ = false;
    bool about_modal_open_ = false;
    bool use_recycle_bin_ = true;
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
};

} // namespace sb
