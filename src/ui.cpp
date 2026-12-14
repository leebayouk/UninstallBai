#include "ui.hpp"
#include "registry_scanner.hpp"
#include "version.hpp"

#include <imgui.h>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sb {

namespace {

constexpr ImVec4 kBgBase      = { 0.047f, 0.055f, 0.075f, 1.0f };
constexpr ImVec4 kBgSurface   = { 0.075f, 0.088f, 0.118f, 1.0f };
constexpr ImVec4 kBgElevated  = { 0.110f, 0.129f, 0.169f, 1.0f };
constexpr ImVec4 kBorder      = { 0.188f, 0.220f, 0.286f, 0.78f };
constexpr ImVec4 kBorderSoft  = { 0.165f, 0.192f, 0.251f, 0.45f };
constexpr ImVec4 kTextPrimary = { 0.937f, 0.949f, 0.976f, 1.0f };
constexpr ImVec4 kTextMuted   = { 0.545f, 0.592f, 0.682f, 1.0f };
constexpr ImVec4 kTextDim     = { 0.392f, 0.435f, 0.518f, 1.0f };
constexpr ImVec4 kDanger      = { 0.914f, 0.286f, 0.325f, 1.0f };
constexpr ImVec4 kSuccess     = { 0.176f, 0.796f, 0.522f, 1.0f };
constexpr ImVec4 kWarning     = { 0.957f, 0.690f, 0.227f, 1.0f };
constexpr ImVec4 kPurple      = { 0.612f, 0.447f, 0.973f, 1.0f };
constexpr ImVec4 kCyan        = { 0.204f, 0.753f, 0.878f, 1.0f };

constexpr ImVec4 kAccentPresets[5] = {
    { 0.247f, 0.525f, 0.980f, 1.0f }, // 0: Blue
    { 0.176f, 0.796f, 0.522f, 1.0f }, // 1: Emerald
    { 0.612f, 0.447f, 0.973f, 1.0f }, // 2: Violet
    { 0.957f, 0.651f, 0.180f, 1.0f }, // 3: Amber
    { 0.941f, 0.329f, 0.463f, 1.0f }  // 4: Rose
};

constexpr const char* kAccentNames[5] = { "Blue", "Emerald", "Violet", "Amber", "Rose" };

bool icontains(const std::string& haystack, const char* needle) {
    if (!needle || needle[0] == '\0') return true;
    auto it = std::search(
        haystack.begin(), haystack.end(),
        needle, needle + std::strlen(needle),
        [](char a, char b) {
            return std::tolower(static_cast<unsigned char>(a)) ==
                   std::tolower(static_cast<unsigned char>(b));
        }
    );
    return it != haystack.end();
}

std::string to_lower_str(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

void draw_app_emblem(ImDrawList* dl, ImVec2 pos, float size, const ImVec4& accent) {
    ImVec2 pmax(pos.x + size, pos.y + size);
    float rad = size * 0.24f;
    dl->AddRectFilled(pos, pmax, color_to_u32(ImVec4(0.082f, 0.114f, 0.176f, 1.0f)), rad);
    dl->AddRect(pos, pmax, color_to_u32(ImVec4(accent.x, accent.y, accent.z, 0.85f)), rad, 0, 1.3f);

    float stroke = std::max(1.6f, size * 0.11f);
    dl->AddLine(ImVec2(pos.x + size * 0.25f, pos.y + size * 0.31f), ImVec2(pos.x + size * 0.73f, pos.y + size * 0.31f), color_to_u32(accent), stroke);
    dl->AddLine(ImVec2(pos.x + size * 0.25f, pos.y + size * 0.46f), ImVec2(pos.x + size * 0.75f, pos.y + size * 0.56f), color_to_u32(kCyan), stroke);
    dl->AddLine(ImVec2(pos.x + size * 0.27f, pos.y + size * 0.70f), ImVec2(pos.x + size * 0.75f, pos.y + size * 0.70f), color_to_u32(kSuccess), stroke);
}

ImVec2 calc_badge_size(const char* text) {
    ImVec2 sz = ImGui::CalcTextSize(text);
    return ImVec2(sz.x + 10.0f, sz.y + 2.0f);
}

void draw_pill_badge_at(ImDrawList* dl, ImVec2 pos, const char* text, const ImVec4& tint) {
    ImVec2 sz = ImGui::CalcTextSize(text);
    ImVec4 bg(tint.x, tint.y, tint.z, 0.15f);
    ImVec4 bd(tint.x, tint.y, tint.z, 0.48f);
    float pad_x = 5.0f;
    float pad_y = 1.0f;
    ImVec2 pmin(pos.x, pos.y);
    ImVec2 pmax(pos.x + sz.x + pad_x * 2.0f, pos.y + sz.y + pad_y * 2.0f);
    dl->AddRectFilled(pmin, pmax, color_to_u32(bg), 4.0f);
    dl->AddRect(pmin, pmax, color_to_u32(bd), 4.0f);
    dl->AddText(ImVec2(pmin.x + pad_x, pmin.y + pad_y), color_to_u32(tint), text);
}

void draw_clipped_text(ImDrawList* dl, float x, float y, float max_w, ImU32 col, const std::string& text) {
    if (max_w <= 6.0f || text.empty()) return;
    ImVec2 full_sz = ImGui::CalcTextSize(text.c_str());
    if (full_sz.x <= max_w) {
        dl->AddText(ImVec2(x, y), col, text.c_str());
        return;
    }

    const float ell_w = ImGui::CalcTextSize("...").x;
    const float avail = max_w - ell_w;
    if (avail <= 4.0f) return;

    // Binary search UTF-8 safe prefix length that fits in avail width
    size_t lo = 0;
    size_t hi = text.size();
    while (lo < hi) {
        size_t mid = lo + (hi - lo + 1) / 2;
        while (mid > lo && (static_cast<unsigned char>(text[mid]) & 0xC0) == 0x80) {
            --mid;
        }
        if (mid == lo) break;
        float w = ImGui::CalcTextSize(text.data(), text.data() + mid).x;
        if (w <= avail) {
            lo = mid;
        } else {
            hi = mid - 1;
        }
    }

    std::string truncated = text.substr(0, lo) + "...";
    dl->AddText(ImVec2(x, y), col, truncated.c_str());
}

} // namespace

AppUI::AppUI() {
    is_admin_ = is_process_elevated();
    cleanup_previous_update_files();
    refresh_history();
    refresh_apps_async();
    check_updates_async(false);
}

AppUI::~AppUI() {
    size_scanner_.stop();
    scan_progress_.cancel.store(true);
    junk_progress_.cancel.store(true);
    update_dl_progress_.cancel.store(true);
    if (active_uninstall_proc_) {
        CloseHandle(active_uninstall_proc_);
        active_uninstall_proc_ = nullptr;
    }
}

void AppUI::load_initial_settings(const AppSettings& s) {
    settings_ = s;
    sort_col_ = static_cast<SortColumn>(std::clamp(settings_.sort_col, 0, 3));
    sort_asc_ = settings_.sort_asc;
}

void AppUI::persist_settings() {
    settings_.sort_col = static_cast<int>(sort_col_);
    settings_.sort_asc = sort_asc_;
    if (hwnd_) {
        RECT rc{};
        if (GetWindowRect(hwnd_, &rc)) {
            int w = rc.right - rc.left;
            int h = rc.bottom - rc.top;
            if (w >= 840 && h >= 500) {
                settings_.window_w = w;
                settings_.window_h = h;
            }
        }
    }
    save_settings(settings_);
}

ImVec4 AppUI::accent_color() const {
    return kAccentPresets[std::clamp(settings_.accent_preset, 0, 4)];
}

ImVec4 AppUI::accent_hover_color() const {
    ImVec4 a = accent_color();
    return ImVec4(std::min(1.0f, a.x + 0.08f), std::min(1.0f, a.y + 0.08f), std::min(1.0f, a.z + 0.08f), 1.0f);
}

void AppUI::apply_theme(float dpi_scale) {
    dpi_scale_ = dpi_scale;
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    s = ImGuiStyle();
    ImGui::StyleColorsDark(&s);

    const bool compact = settings_.compact_density;
    const ImVec4 acc = accent_color();

    s.WindowRounding      = 0.0f;
    s.ChildRounding       = 8.0f;
    s.FrameRounding       = 5.0f;
    s.PopupRounding       = 8.0f;
    s.ScrollbarRounding   = 5.0f;
    s.GrabRounding        = 5.0f;
    s.WindowPadding       = ImVec2(12.0f, 10.0f);
    s.FramePadding        = compact ? ImVec2(8.0f, 4.0f) : ImVec2(10.0f, 6.0f);
    s.ItemSpacing         = compact ? ImVec2(7.0f, 5.0f) : ImVec2(9.0f, 7.0f);
    s.CellPadding         = compact ? ImVec2(8.0f, 3.0f) : ImVec2(10.0f, 6.0f);
    s.ScrollbarSize       = 8.0f;
    s.WindowBorderSize    = 0.0f;
    s.ChildBorderSize     = 1.0f;
    s.FrameBorderSize     = 1.0f;
    s.PopupBorderSize     = 1.0f;
    s.SelectableTextAlign = ImVec2(0.0f, 0.5f);

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]             = kBgBase;
    c[ImGuiCol_ChildBg]              = kBgSurface;
    c[ImGuiCol_PopupBg]              = kBgElevated;
    c[ImGuiCol_Border]               = kBorder;
    c[ImGuiCol_Text]                 = kTextPrimary;
    c[ImGuiCol_TextDisabled]         = kTextMuted;
    c[ImGuiCol_FrameBg]              = ImVec4(0.102f, 0.118f, 0.157f, 1.0f);
    c[ImGuiCol_FrameBgHovered]       = ImVec4(0.137f, 0.157f, 0.204f, 1.0f);
    c[ImGuiCol_FrameBgActive]        = ImVec4(0.165f, 0.192f, 0.247f, 1.0f);
    c[ImGuiCol_Button]               = kBgElevated;
    c[ImGuiCol_ButtonHovered]        = ImVec4(0.161f, 0.188f, 0.243f, 1.0f);
    c[ImGuiCol_ButtonActive]         = acc;
    c[ImGuiCol_Header]               = ImVec4(acc.x, acc.y, acc.z, 0.18f);
    c[ImGuiCol_HeaderHovered]        = ImVec4(acc.x, acc.y, acc.z, 0.24f);
    c[ImGuiCol_HeaderActive]         = ImVec4(acc.x, acc.y, acc.z, 0.34f);
    c[ImGuiCol_TableHeaderBg]        = ImVec4(0.094f, 0.112f, 0.151f, 1.0f);
    c[ImGuiCol_TableRowBg]           = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TableRowBgAlt]        = ImVec4(1.0f, 1.0f, 1.0f, 0.018f);
    c[ImGuiCol_TableBorderLight]     = ImVec4(0.165f, 0.196f, 0.258f, 0.36f);
    c[ImGuiCol_TableBorderStrong]    = kBorder;
    c[ImGuiCol_CheckMark]            = acc;
    c[ImGuiCol_ScrollbarBg]          = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab]        = ImVec4(0.26f, 0.30f, 0.38f, 0.65f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.36f, 0.41f, 0.50f, 0.85f);
    c[ImGuiCol_ScrollbarGrabActive]  = acc;

    s.ScaleAllSizes(dpi_scale_);
}

void AppUI::refresh_apps_async() {
    if (is_refreshing_) return;
    is_refreshing_ = true;
    refresh_future_ = std::async(std::launch::async, []() {
        return scan_installed_apps();
    });
}

void AppUI::refresh_startup_async() {
    if (is_scanning_startup_) return;
    is_scanning_startup_ = true;
    startup_future_ = std::async(std::launch::async, []() {
        return scan_startup_items();
    });
}

void AppUI::refresh_history() {
    history_ = load_history();
}

void AppUI::start_junk_scan() {
    if (is_scanning_junk_) return;
    junk_items_.clear();
    junk_progress_.cancel.store(false);
    junk_progress_.fraction.store(0.0f);
    junk_bar_anim_ = 0.0f;
    is_scanning_junk_ = true;
    junk_scanned_once_ = true;
    junk_future_ = std::async(std::launch::async, [this]() {
        return scan_junk_items(junk_progress_);
    });
}

void AppUI::check_updates_async(bool user_initiated) {
    if (is_checking_updates_ || is_downloading_update_) return;
    is_checking_updates_ = true;
    update_check_manual_ = user_initiated;
    update_check_future_ = std::async(std::launch::async, []() {
        return check_for_updates(kAppVersion, kGithubRepo);
    });
}

void AppUI::start_update_download() {
    if (is_downloading_update_ || !update_info_.available) return;
    is_downloading_update_ = true;
    update_dl_progress_.cancel.store(false);
    update_dl_progress_.fraction.store(0.0f);
    update_bar_anim_ = 0.0f;

    UpdateInfo copy = update_info_;
    update_dl_future_ = std::async(std::launch::async, [this, copy]() {
        return download_and_apply_update(copy, update_dl_progress_);
    });
}

void AppUI::request_uninstall(const InstalledApp& app, bool quiet) {
    auto procs = find_running_processes_in_dir(app.install_location);
    if (!procs.empty()) {
        blocking_procs_ = std::move(procs);
        pending_action_app_ = app;
        pending_action_kind_ = quiet ? PendingActionKind::QuietUninstall : PendingActionKind::Uninstall;
        proc_blocker_open_ = true;
        return;
    }
    execute_uninstall(app, quiet);
}

void AppUI::request_force_remove(const InstalledApp& app) {
    auto procs = find_running_processes_in_dir(app.install_location);
    if (!procs.empty()) {
        blocking_procs_ = std::move(procs);
        pending_action_app_ = app;
        pending_action_kind_ = PendingActionKind::ForceRemove;
        proc_blocker_open_ = true;
        return;
    }
    start_leftover_scan(app, true);
}

void AppUI::execute_uninstall(const InstalledApp& app, bool quiet) {
    if (active_uninstall_proc_) {
        push_toast("An uninstaller is already running.", kWarning);
        return;
    }

    HANDLE proc = nullptr;
    if (!launch_uninstaller(app, quiet, &proc)) {
        push_toast("Failed to launch uninstaller. Try Force Remove.", kDanger);
        return;
    }

    active_uninstall_app_ = app;
    append_history(quiet ? "Quiet Uninstall" : "Uninstall", app.name, app.estimated_size_kb * 1024ULL);
    refresh_history();

    if (proc) {
        active_uninstall_proc_ = proc;
        push_toast("Uninstalling " + app.name + "...", accent_color());
    } else {
        push_toast("Uninstaller launched for " + app.name, accent_color());
    }
}

void AppUI::start_batch_uninstall() {
    if (active_uninstall_proc_ || batch_running_) {
        push_toast("Another uninstall is already in progress.", kWarning);
        return;
    }
    batch_queue_.clear();
    for (auto& a : apps_) {
        if (a.selected_batch) {
            batch_queue_.push_back(a);
            a.selected_batch = false;
        }
    }
    if (batch_queue_.empty()) return;

    batch_running_ = true;
    InstalledApp next = batch_queue_.front();
    batch_queue_.pop_front();
    execute_uninstall(next, settings_.quiet_batch);
}

void AppUI::start_leftover_scan(const InstalledApp& app, bool include_uninstall_key) {
    if (is_scanning_leftovers_) return;
    scan_target_app_ = app;
    leftovers_.clear();
    scan_progress_.cancel.store(false);
    scan_progress_.fraction.store(0.0f);
    scan_bar_anim_ = 0.0f;
    is_scanning_leftovers_ = true;
    leftover_modal_open_ = true;

    scan_future_ = std::async(std::launch::async, [this, app, include_uninstall_key]() {
        return scan_leftovers(app, include_uninstall_key, scan_progress_);
    });
}

void AppUI::start_signature_check(const InstalledApp& app) {
    if (app.id.empty() || sig_cache_.contains(app.id) || sig_checking_id_ == app.id) return;
    if (sig_future_.valid() && sig_future_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;

    sig_checking_id_ = app.id;
    InstalledApp copy = app;
    sig_future_ = std::async(std::launch::async, [copy]() {
        return verify_app_signature(copy);
    });
}

void AppUI::push_toast(const std::string& msg, const ImVec4& accent) {
    toasts_.push_back(Toast{ msg, accent, 0.0f, 3.6f, SpringFloat{} });
    if (toasts_.size() > 4) {
        toasts_.erase(toasts_.begin());
    }
}

int AppUI::count_batch_selected() const {
    int n = 0;
    for (const auto& a : apps_) {
        if (a.selected_batch) ++n;
    }
    return n;
}

void AppUI::handle_shortcuts() {
    ImGuiIO& io = ImGui::GetIO();
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F, false)) {
        focus_search_ = true;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) {
        if (workspace_ == WorkspaceTab::Apps && !is_refreshing_) refresh_apps_async();
        else if (workspace_ == WorkspaceTab::Startup && !is_scanning_startup_) refresh_startup_async();
        else if (workspace_ == WorkspaceTab::History) refresh_history();
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        if (hunter_active_) {
            hunter_active_ = false;
            push_toast("Hunter Mode cancelled.", kTextMuted);
            return;
        }
        if (!leftover_modal_open_ && !about_modal_open_ && !settings_modal_open_ && !proc_blocker_open_) {
            if (search_buf_[0] != '\0') {
                search_buf_[0] = '\0';
                rebuild_filtered_indices();
            } else if (!selected_id_.empty()) {
                selected_id_.clear();
                has_hunter_portable_ = false;
            }
        }
    }
    if (workspace_ == WorkspaceTab::Apps && !io.WantTextInput &&
        !leftover_modal_open_ && !about_modal_open_ && !settings_modal_open_ && !proc_blocker_open_ &&
        !selected_id_.empty() && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
        for (const auto& a : apps_) {
            if (a.id == selected_id_) {
                request_uninstall(a, false);
                break;
            }
        }
    }
}

void AppUI::poll_hunter_mode() {
    if (!hunter_active_) return;
    if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) {
        hunter_active_ = false;
        push_toast("Hunter Mode cancelled.", kTextMuted);
        return;
    }

    bool lbtn = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    bool clicked = lbtn && !hunter_prev_lbtn_;
    hunter_prev_lbtn_ = lbtn;

    if (!clicked) return;

    HunterTarget tgt = resolve_window_at_cursor();
    if (!tgt.valid) return;

    hunter_active_ = false;
    workspace_ = WorkspaceTab::Apps;

    // Try matching the clicked window's folder to an installed app
    std::string tgt_dir_low = to_lower_str(tgt.install_dir);
    std::string tgt_exe_low = to_lower_str(tgt.exe_name);
    const InstalledApp* matched = nullptr;

    for (const auto& a : apps_) {
        if (!a.install_location.empty()) {
            std::string loc_low = to_lower_str(a.install_location);
            if (tgt_dir_low.rfind(loc_low, 0) == 0 || loc_low.rfind(tgt_dir_low, 0) == 0) {
                matched = &a;
                break;
            }
        }
    }

    if (matched) {
        has_hunter_portable_ = false;
        selected_id_ = matched->id;
        push_toast("Hunter matched: " + matched->name, kSuccess);
    } else {
        hunter_portable_app_ = InstalledApp{};
        hunter_portable_app_.id = "HUNTER\\" + tgt.exe_path;
        hunter_portable_app_.name = tgt.window_title.empty() ? tgt.exe_name : tgt.window_title;
        hunter_portable_app_.publisher = "Portable / Unregistered (" + tgt.exe_name + ")";
        hunter_portable_app_.install_location = tgt.install_dir;
        hunter_portable_app_.display_icon = tgt.exe_path;
        hunter_portable_app_.hive = RegHive::HKCU;
        has_hunter_portable_ = true;
        selected_id_ = hunter_portable_app_.id;
        push_toast("Hunter targeted portable app: " + tgt.exe_name, kWarning);
    }

    if (hwnd_) {
        SetForegroundWindow(hwnd_);
    }
}

void AppUI::poll_async_tasks() {
    if (is_refreshing_ && refresh_future_.valid() &&
        refresh_future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        apps_ = refresh_future_.get();
        is_refreshing_ = false;
        row_hover_anim_.clear();
        sig_cache_.clear();
        if (icons_) icons_->clear_entries();
        orphan_count_ = 0;
        store_count_ = 0;
        game_count_ = 0;
        for (const auto& a : apps_) {
            if (a.is_orphan) ++orphan_count_;
            if (a.hive == RegHive::StoreAppX) ++store_count_;
            if (a.hive == RegHive::GameLauncher) ++game_count_;
        }
        rebuild_filtered_indices();
        size_scanner_.start(apps_);
    }

    {
        std::vector<SizeResult> size_updates;
        if (size_scanner_.poll_results(size_updates)) {
            std::unordered_map<std::string, uint64_t> by_id;
            by_id.reserve(size_updates.size());
            for (const auto& r : size_updates) by_id[r.id] = r.size_kb;

            bool any_updated = false;
            for (auto& a : apps_) {
                auto it = by_id.find(a.id);
                if (it != by_id.end() && it->second > 0) {
                    a.estimated_size_kb = it->second;
                    a.size_from_disk = true;
                    any_updated = true;
                }
            }
            if (any_updated) {
                if (sort_col_ == SortColumn::Size || filter_ == AppFilter::Large) {
                    rebuild_filtered_indices();
                } else {
                    shown_size_kb_ = 0;
                    max_shown_size_kb_ = 1;
                    for (int idx : filtered_indices_) {
                        uint64_t kb = apps_[idx].estimated_size_kb;
                        shown_size_kb_ += kb;
                        if (kb > max_shown_size_kb_) max_shown_size_kb_ = kb;
                    }
                }
            }
        }
    }

    if (is_scanning_startup_ && startup_future_.valid() &&
        startup_future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        startup_items_ = startup_future_.get();
        is_scanning_startup_ = false;
        startup_loaded_ = true;
    }

    if (is_scanning_junk_ && junk_future_.valid() &&
        junk_future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        junk_items_ = junk_future_.get();
        is_scanning_junk_ = false;
        if (junk_items_.empty()) {
            push_toast("System clean! No empty folders or dead shortcuts found.", kSuccess);
        }
    }

    if (!sig_checking_id_.empty() && sig_future_.valid() &&
        sig_future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        sig_cache_[sig_checking_id_] = sig_future_.get();
        sig_checking_id_.clear();
    }

    if (is_checking_updates_ && update_check_future_.valid() &&
        update_check_future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        update_info_ = update_check_future_.get();
        is_checking_updates_ = false;
        if (update_info_.available) {
            update_banner_dismissed_ = false;
            push_toast("Update available: " + update_info_.latest_version, accent_color());
        } else if (update_check_manual_) {
            if (!update_info_.error.empty()) {
                push_toast("Update check: " + update_info_.error, kWarning);
            } else {
                push_toast("SweepBai v" + std::string(kAppVersion) + " is up to date.", kSuccess);
            }
        }
    }

    if (is_downloading_update_ && update_dl_future_.valid() &&
        update_dl_future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        UpdateApplyResult res = update_dl_future_.get();
        is_downloading_update_ = false;
        if (res.applied) {
            should_quit_ = true;
            PostQuitMessage(0);
        } else {
            push_toast(res.error.empty() ? "Update failed." : res.error, kDanger);
        }
    }

    if (active_uninstall_proc_) {
        DWORD wait = WaitForSingleObject(active_uninstall_proc_, 0);
        if (wait == WAIT_OBJECT_0) {
            CloseHandle(active_uninstall_proc_);
            active_uninstall_proc_ = nullptr;

            if (batch_running_ && !batch_queue_.empty()) {
                InstalledApp next = batch_queue_.front();
                batch_queue_.pop_front();
                execute_uninstall(next, settings_.quiet_batch);
            } else {
                bool was_batch = batch_running_;
                batch_running_ = false;
                refresh_apps_async();
                if (was_batch) {
                    push_toast("Batch uninstall queue completed.", kSuccess);
                } else {
                    push_toast("Uninstaller finished. Scanning leftovers...", kSuccess);
                    if (active_uninstall_app_.hive != RegHive::StoreAppX) {
                        start_leftover_scan(active_uninstall_app_, false);
                    }
                }
            }
        }
    }

    if (is_scanning_leftovers_ && scan_future_.valid() &&
        scan_future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        leftovers_ = scan_future_.get();
        is_scanning_leftovers_ = false;
        if (leftovers_.empty()) {
            push_toast("Clean! No leftovers found for " + scan_target_app_.name, kSuccess);
        }
    }
}

void AppUI::rebuild_filtered_indices() {
    filtered_indices_.clear();
    filtered_indices_.reserve(apps_.size());
    shown_size_kb_ = 0;
    max_shown_size_kb_ = 1;

    for (int i = 0; i < static_cast<int>(apps_.size()); ++i) {
        const auto& a = apps_[i];

        switch (filter_) {
            case AppFilter::All:
                if (a.is_system_component || a.hive == RegHive::StoreAppX) continue;
                break;
            case AppFilter::Games:
                if (a.hive != RegHive::GameLauncher) continue;
                break;
            case AppFilter::Store:
                if (a.hive != RegHive::StoreAppX) continue;
                break;
            case AppFilter::Large:
                if (a.estimated_size_kb < 102400) continue;
                break;
            case AppFilter::Orphans:
                if (!a.is_orphan) continue;
                break;
            case AppFilter::System:
                if (!a.is_system_component) continue;
                break;
        }

        if (search_buf_[0] != '\0') {
            if (!icontains(a.name, search_buf_) && !icontains(a.publisher, search_buf_)) {
                continue;
            }
        }
        filtered_indices_.push_back(i);
        shown_size_kb_ += a.estimated_size_kb;
        if (a.estimated_size_kb > max_shown_size_kb_) {
            max_shown_size_kb_ = a.estimated_size_kb;
        }
    }

    std::sort(filtered_indices_.begin(), filtered_indices_.end(), [&](int ia, int ib) {
        const auto& a = apps_[ia];
        const auto& b = apps_[ib];
        int cmp = 0;
        switch (sort_col_) {
            case SortColumn::Name:
                cmp = _stricmp(a.name.c_str(), b.name.c_str());
                break;
            case SortColumn::Publisher:
                cmp = _stricmp(a.publisher.c_str(), b.publisher.c_str());
                break;
            case SortColumn::Size:
                cmp = (a.estimated_size_kb < b.estimated_size_kb) ? -1 :
                      (a.estimated_size_kb > b.estimated_size_kb ? 1 : 0);
                break;
            case SortColumn::Date:
                cmp = format_install_date(a.install_date).compare(format_install_date(b.install_date));
                break;
        }
        return sort_asc_ ? (cmp < 0) : (cmp > 0);
    });
}

bool AppUI::render(float dt) {
    if (icons_) icons_->begin_frame();
    poll_async_tasks();
    poll_hunter_mode();
    handle_shortcuts();

    bool animating = is_refreshing_ || is_scanning_leftovers_ || is_scanning_startup_ || is_scanning_junk_ ||
                     is_checking_updates_ || is_downloading_update_ || hunter_active_ ||
                     !sig_checking_id_.empty() || (active_uninstall_proc_ != nullptr) || !toasts_.empty();
    if (is_refreshing_ || is_downloading_update_ || is_scanning_junk_) {
        shimmer_time_ += dt;
    }

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);

    ImGuiWindowFlags root_flags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoBringToFrontOnFocus;

    ImGui::Begin("##SweepBaiRoot", nullptr, root_flags);

    draw_top_bar();
    draw_workspace_bar();

    if (hunter_active_) {
        draw_hunter_banner();
    }

    bool show_banner = (update_info_.available && !update_banner_dismissed_) || is_downloading_update_;
    if (update_banner_spring_.step(show_banner ? 1.0f : 0.0f, 280.0f, 28.0f, dt)) {
        animating = true;
    }
    if (update_banner_spring_.value > 0.02f) {
        draw_update_banner(dt);
    }

    const float status_bar_h = 22.0f;

    if (workspace_ == WorkspaceTab::Apps) {
        if (draw_filter_bar(dt)) animating = true;

        float target_drawer = selected_id_.empty() ? 0.0f : 1.0f;
        if (drawer_spring_.step(target_drawer, 300.0f, 30.0f, dt)) animating = true;

        int batch_count = count_batch_selected();
        if (batch_bar_spring_.step(batch_count > 0 ? 1.0f : 0.0f, 300.0f, 28.0f, dt)) animating = true;

        float batch_bar_h = 44.0f * std::clamp(batch_bar_spring_.value, 0.0f, 1.0f);
        float bottom_reserve = status_bar_h + 6.0f + (batch_bar_h > 4.0f ? (batch_bar_h + 6.0f) : 0.0f);
        float max_drawer_w = std::min(335.0f, ImGui::GetContentRegionAvail().x * 0.36f);
        float current_drawer_w = max_drawer_w * std::clamp(drawer_spring_.value, 0.0f, 1.0f);

        draw_app_table(dt, current_drawer_w, bottom_reserve);
        if (current_drawer_w > 8.0f) {
            ImGui::SameLine();
            draw_details_drawer(current_drawer_w, bottom_reserve);
        }
        if (batch_bar_h > 4.0f) {
            draw_batch_bar(batch_bar_h);
        }
    } else if (workspace_ == WorkspaceTab::Startup) {
        if (!startup_loaded_ && !is_scanning_startup_) refresh_startup_async();
        draw_startup_view(status_bar_h + 6.0f);
    } else if (workspace_ == WorkspaceTab::JunkSweep) {
        draw_junk_view(dt, status_bar_h + 6.0f);
    } else if (workspace_ == WorkspaceTab::History) {
        draw_history_view(status_bar_h + 6.0f);
    }

    draw_status_bar();
    draw_proc_blocker_modal();
    draw_leftover_modal(dt);
    draw_settings_modal();
    draw_about_modal();
    draw_toasts(dt);

    ImGui::End();

    for (auto& [id, v] : row_hover_anim_) {
        if (v > 0.001f && v < 0.999f) {
            animating = true;
            break;
        }
    }

    if (icons_ && icons_->has_pending_loads()) animating = true;
    return animating;
}

void AppUI::draw_top_bar() {
    const ImVec4 acc = accent_color();
    float frame_h = ImGui::GetFrameHeight();
    float emblem_sz = std::max(20.0f, frame_h - 2.0f);
    ImVec2 emb_pos = ImGui::GetCursorScreenPos();
    emb_pos.y += (frame_h - emblem_sz) * 0.5f;
    ImTextureID brand_tex = icons_ ? icons_->brand_icon() : static_cast<ImTextureID>(0);
    if (brand_tex != static_cast<ImTextureID>(0)) {
        ImGui::GetWindowDrawList()->AddImage(brand_tex, emb_pos, ImVec2(emb_pos.x + emblem_sz, emb_pos.y + emblem_sz));
    } else {
        draw_app_emblem(ImGui::GetWindowDrawList(), emb_pos, emblem_sz, acc);
    }
    ImGui::Dummy(ImVec2(emblem_sz, frame_h));

    ImGui::SameLine(0.0f, 8.0f);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(kTextPrimary, "SweepBai");

    ImGui::SameLine(0.0f, 6.0f);
    char ver_lbl[24];
    std::snprintf(ver_lbl, sizeof(ver_lbl), "v%s", kAppVersion);
    ImVec2 ver_sz = calc_badge_size(ver_lbl);
    ImVec2 ver_pos = ImGui::GetCursorScreenPos();
    ver_pos.y += (frame_h - ver_sz.y) * 0.5f;
    draw_pill_badge_at(ImGui::GetWindowDrawList(), ver_pos, ver_lbl, acc);
    ImGui::Dummy(ImVec2(ver_sz.x, frame_h));

    ImGui::SameLine(0.0f, 6.0f);
    if (is_admin_) {
        ImVec2 adm_sz = calc_badge_size("ADMIN");
        ImVec2 adm_pos = ImGui::GetCursorScreenPos();
        adm_pos.y += (frame_h - adm_sz.y) * 0.5f;
        draw_pill_badge_at(ImGui::GetWindowDrawList(), adm_pos, "ADMIN", kSuccess);
        ImGui::Dummy(ImVec2(adm_sz.x, frame_h));
    } else {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(kWarning.x, kWarning.y, kWarning.z, 0.16f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(kWarning.x, kWarning.y, kWarning.z, 0.28f));
        ImGui::PushStyleColor(ImGuiCol_Text, kWarning);
        if (ImGui::Button("Elevate", ImVec2(64.0f, 0.0f))) {
            if (relaunch_as_admin()) {
                should_quit_ = true;
                PostQuitMessage(0);
            } else {
                push_toast("Elevation cancelled.", kWarning);
            }
        }
        ImGui::PopStyleColor(3);
    }

    float left_end = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
    float search_w = 185.0f;
    bool has_search = (search_buf_[0] != '\0');
    float clear_w = has_search ? 22.0f : 0.0f;
    float right_w = search_w + (has_search ? (clear_w + 4.0f) : 0.0f) + 7.0f + 64.0f + 7.0f + 62.0f + 7.0f + 68.0f + 7.0f + 66.0f + 7.0f + 64.0f + 7.0f + 54.0f;
    float target_x = ImGui::GetWindowWidth() - right_w - 12.0f;
    if (target_x > left_end + 10.0f) {
        ImGui::SameLine(target_x);
    } else {
        ImGui::SameLine();
    }

    if (focus_search_) {
        ImGui::SetKeyboardFocusHere();
        focus_search_ = false;
    }
    ImGui::SetNextItemWidth(search_w);
    if (ImGui::InputTextWithHint("##Search", "Search... (Ctrl+F)", search_buf_, sizeof(search_buf_))) {
        rebuild_filtered_indices();
    }

    if (has_search) {
        ImGui::SameLine(0.0f, 4.0f);
        if (ImGui::Button("x##ClearSearch", ImVec2(clear_w, 0.0f))) {
            search_buf_[0] = '\0';
            rebuild_filtered_indices();
        }
    }

    ImGui::SameLine();
    if (hunter_active_) {
        ImGui::PushStyleColor(ImGuiCol_Button, kWarning);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.06f, 0.08f, 1.0f));
    }
    if (ImGui::Button("Hunter", ImVec2(64.0f, 0.0f))) {
        hunter_active_ = !hunter_active_;
        hunter_prev_lbtn_ = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
        if (hunter_active_) {
            push_toast("Hunter Mode active: click any app window.", kWarning);
        }
    }
    if (hunter_active_) ImGui::PopStyleColor(2);

    ImGui::SameLine();
    if (ImGui::Button("Export", ImVec2(62.0f, 0.0f))) {
        std::string saved;
        if (export_apps_csv(apps_, saved)) {
            push_toast("Exported to Desktop: SweepBai_Apps.csv", kSuccess);
        } else {
            push_toast("Export failed.", kDanger);
        }
    }

    ImGui::SameLine();
    if (ImGui::Button("Settings", ImVec2(68.0f, 0.0f))) {
        settings_modal_open_ = true;
    }

    ImGui::SameLine();
    if (is_checking_updates_) {
        ImGui::BeginDisabled();
        ImGui::Button("...", ImVec2(66.0f, 0.0f));
        ImGui::EndDisabled();
    } else if (ImGui::Button("Updates", ImVec2(66.0f, 0.0f))) {
        check_updates_async(true);
    }

    ImGui::SameLine();
    if (is_refreshing_) {
        ImGui::BeginDisabled();
        ImGui::Button("Scan...", ImVec2(64.0f, 0.0f));
        ImGui::EndDisabled();
    } else if (ImGui::Button("Refresh", ImVec2(64.0f, 0.0f))) {
        if (workspace_ == WorkspaceTab::Startup) refresh_startup_async();
        else if (workspace_ == WorkspaceTab::History) refresh_history();
        else refresh_apps_async();
    }

    ImGui::SameLine();
    if (ImGui::Button("About", ImVec2(54.0f, 0.0f))) {
        about_modal_open_ = true;
    }

    if (is_refreshing_) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 pos = ImGui::GetCursorScreenPos();
        float w = ImGui::GetContentRegionAvail().x;
        float seg_w = w * 0.28f;
        float t = std::fmod(shimmer_time_ * 1.4f, 1.0f);
        float x0 = pos.x + (w + seg_w) * t - seg_w;
        float x1 = std::min(pos.x + w, x0 + seg_w);
        x0 = std::max(pos.x, x0);
        dl->AddRectFilled(ImVec2(pos.x, pos.y), ImVec2(pos.x + w, pos.y + 2.0f), color_to_u32(kBorderSoft));
        if (x1 > x0) {
            dl->AddRectFilled(ImVec2(x0, pos.y), ImVec2(x1, pos.y + 2.0f), color_to_u32(acc), 2.0f);
        }
    }
}

void AppUI::draw_workspace_bar() {
    const ImVec4 acc = accent_color();
    struct WTab { const char* label; WorkspaceTab tab; };
    const WTab tabs[] = {
        { "Installed Apps", WorkspaceTab::Apps },
        { "Startup Manager", WorkspaceTab::Startup },
        { "Junk Sweep", WorkspaceTab::JunkSweep },
        { "History & Undo", WorkspaceTab::History }
    };

    for (int i = 0; i < 4; ++i) {
        if (i > 0) ImGui::SameLine(0.0f, 4.0f);
        bool active = (workspace_ == tabs[i].tab);
        if (active) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(acc.x, acc.y, acc.z, 0.22f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(acc.x, acc.y, acc.z, 0.75f));
            ImGui::PushStyleColor(ImGuiCol_Text, kTextPrimary);
        } else {
            ImGui::PushStyleColor(ImGuiCol_Button, kBgSurface);
            ImGui::PushStyleColor(ImGuiCol_Border, kBorderSoft);
            ImGui::PushStyleColor(ImGuiCol_Text, kTextMuted);
        }
        if (ImGui::Button(tabs[i].label, ImVec2(0.0f, 26.0f))) {
            workspace_ = tabs[i].tab;
            if (workspace_ == WorkspaceTab::History) refresh_history();
        }
        ImGui::PopStyleColor(3);
    }
}

void AppUI::draw_hunter_banner() {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(kWarning.x, kWarning.y, kWarning.z, 0.14f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(kWarning.x, kWarning.y, kWarning.z, 0.55f));
    ImGui::BeginChild("##HunterBanner", ImVec2(0.0f, 34.0f), ImGuiChildFlags_Borders);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(kWarning, "HUNTER MODE: Click any open application window to inspect or force-remove it. Press Esc to cancel.");
    float rx = ImGui::GetWindowWidth() - 94.0f;
    if (rx > 460.0f) ImGui::SameLine(rx);
    if (ImGui::Button("Cancel##Hunter", ImVec2(76.0f, 0.0f))) {
        hunter_active_ = false;
    }
    ImGui::EndChild();
    ImGui::PopStyleColor(2);
}

void AppUI::draw_update_banner(float dt) {
    const ImVec4 acc = accent_color();
    float h = 38.0f * std::clamp(update_banner_spring_.value, 0.0f, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(acc.x, acc.y, acc.z, 0.14f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(acc.x, acc.y, acc.z, 0.50f));
    ImGui::BeginChild("##UpdateBanner", ImVec2(0.0f, h), ImGuiChildFlags_Borders);

    if (is_downloading_update_) {
        float target = update_dl_progress_.fraction.load();
        update_bar_anim_ = exp_decay(update_bar_anim_, target, 12.0f, dt);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(kTextPrimary, "Downloading %s...", update_info_.latest_version.c_str());
        ImGui::SameLine();
        ImGui::ProgressBar(update_bar_anim_, ImVec2(-92.0f, 18.0f));
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(76.0f, 0.0f))) {
            update_dl_progress_.cancel.store(true);
        }
    } else {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(kTextPrimary, "SweepBai %s is available (SHA-256 verified).", update_info_.latest_version.c_str());
        float right_x = ImGui::GetWindowWidth() - 182.0f;
        if (right_x > 280.0f) ImGui::SameLine(right_x);
        ImGui::PushStyleColor(ImGuiCol_Button, acc);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, accent_hover_color());
        if (ImGui::Button("Update Now", ImVec2(98.0f, 0.0f))) {
            start_update_download();
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
        if (ImGui::Button("Later", ImVec2(60.0f, 0.0f))) {
            update_banner_dismissed_ = true;
        }
    }

    ImGui::EndChild();
    ImGui::PopStyleColor(2);
}

bool AppUI::draw_filter_bar(float dt) {
    const ImVec4 acc = accent_color();
    char games_lbl[48];
    char store_lbl[48];
    char orphan_lbl[48];
    std::snprintf(games_lbl, sizeof(games_lbl), "Games (%d)", game_count_);
    std::snprintf(store_lbl, sizeof(store_lbl), "Store (%d)", store_count_);
    std::snprintf(orphan_lbl, sizeof(orphan_lbl), "Orphans (%d)", orphan_count_);

    struct Pill { const char* label; AppFilter val; };
    const Pill pills[] = {
        { "All Apps", AppFilter::All },
        { games_lbl,  AppFilter::Games },
        { store_lbl,  AppFilter::Store },
        { "100MB+",   AppFilter::Large },
        { orphan_lbl, AppFilter::Orphans },
        { "System",   AppFilter::System }
    };

    ImDrawList* dl = ImGui::GetWindowDrawList();
    float active_x = 0.0f;
    float active_w = 0.0f;
    float base_y = ImGui::GetCursorScreenPos().y;
    float pill_h = 25.0f;

    if (tab_pill_initialized_) {
        dl->AddRectFilled(
            ImVec2(tab_pill_x_.value, base_y),
            ImVec2(tab_pill_x_.value + tab_pill_w_.value, base_y + pill_h),
            color_to_u32(ImVec4(acc.x, acc.y, acc.z, 0.22f)),
            5.0f
        );
        dl->AddRect(
            ImVec2(tab_pill_x_.value, base_y),
            ImVec2(tab_pill_x_.value + tab_pill_w_.value, base_y + pill_h),
            color_to_u32(ImVec4(acc.x, acc.y, acc.z, 0.68f)),
            5.0f
        );
    }

    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    for (int i = 0; i < 6; ++i) {
        if (i > 0) ImGui::SameLine(0.0f, 4.0f);
        bool active = (filter_ == pills[i].val);

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 1.0f, 1.0f, 0.06f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1.0f, 1.0f, 1.0f, 0.10f));
        ImGui::PushStyleColor(ImGuiCol_Text, active ? kTextPrimary : kTextMuted);

        ImVec2 pos = ImGui::GetCursorScreenPos();
        if (ImGui::Button(pills[i].label, ImVec2(0.0f, pill_h))) {
            filter_ = pills[i].val;
            rebuild_filtered_indices();
        }
        ImVec2 rmax = ImGui::GetItemRectMax();
        if (active) {
            active_x = pos.x;
            active_w = rmax.x - pos.x;
        }

        ImGui::PopStyleColor(4);
    }
    ImGui::PopStyleVar();

    char summary[96];
    std::snprintf(summary, sizeof(summary), "%zu apps  |  %s",
                  filtered_indices_.size(), format_size_kb(shown_size_kb_).c_str());
    float sum_w = ImGui::CalcTextSize(summary).x;
    float sum_x = ImGui::GetWindowWidth() - sum_w - 14.0f;
    float tabs_end = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
    if (sum_x > tabs_end + 14.0f) {
        ImGui::SameLine(sum_x);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(kTextMuted, "%s", summary);
    }

    bool moving = false;
    if (active_w > 1.0f) {
        if (!tab_pill_initialized_) {
            tab_pill_x_.value = active_x;
            tab_pill_w_.value = active_w;
            tab_pill_initialized_ = true;
        } else {
            moving |= tab_pill_x_.step(active_x, 360.0f, 30.0f, dt);
            moving |= tab_pill_w_.step(active_w, 360.0f, 30.0f, dt);
        }
    }
    return moving;
}

void AppUI::draw_app_table(float dt, float drawer_width, float bottom_reserve) {
    const ImVec4 acc = accent_color();
    float table_w = ImGui::GetContentRegionAvail().x - (drawer_width > 8.0f ? (drawer_width + 8.0f) : 0.0f);
    if (table_w < 200.0f) table_w = 200.0f;
    float table_h = std::max(120.0f, ImGui::GetContentRegionAvail().y - bottom_reserve);

    // Zero inner padding so the table header sits flush inside the rounded card
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::BeginChild("##AppListCard", ImVec2(table_w, table_h), ImGuiChildFlags_Borders);
    ImGui::PopStyleVar();

    ImGuiTableFlags flags =
        ImGuiTableFlags_RowBg |
        ImGuiTableFlags_Resizable |
        ImGuiTableFlags_Sortable |
        ImGuiTableFlags_ScrollY |
        ImGuiTableFlags_BordersInnerH |
        ImGuiTableFlags_PadOuterX;

    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(10.0f, settings_.compact_density ? 5.0f : 7.0f));
    if (ImGui::BeginTable("##AppsTable", 4, flags)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Program",   ImGuiTableColumnFlags_WidthStretch, 0.46f);
        ImGui::TableSetupColumn("Publisher", ImGuiTableColumnFlags_WidthStretch, 0.28f);
        ImGui::TableSetupColumn("Size",      ImGuiTableColumnFlags_WidthFixed,   108.0f);
        ImGui::TableSetupColumn("Installed", ImGuiTableColumnFlags_WidthFixed,   104.0f);

        // Styled header row with consistent vertical padding
        ImGui::PushStyleColor(ImGuiCol_Text, kTextMuted);
        ImGui::TableHeadersRow();
        ImGui::PopStyleColor();

        if (ImGuiTableSortSpecs* specs = ImGui::TableGetSortSpecs()) {
            if (specs->SpecsDirty && specs->SpecsCount > 0) {
                const auto& sp = specs->Specs[0];
                if (sp.ColumnIndex >= 0 && sp.ColumnIndex <= 3) {
                    sort_col_ = static_cast<SortColumn>(sp.ColumnIndex);
                    sort_asc_ = (sp.SortDirection == ImGuiSortDirection_Ascending);
                    rebuild_filtered_indices();
                    persist_settings();
                }
                specs->SpecsDirty = false;
            }
        }

        const float font_h = ImGui::GetTextLineHeight();
        const float row_h = settings_.compact_density
            ? std::max(28.0f, font_h + 10.0f)
            : std::max(34.0f, font_h + 16.0f);

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(filtered_indices_.size()));
        while (clipper.Step()) {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                InstalledApp& app = apps_[filtered_indices_[row]];
                bool is_selected = (app.id == selected_id_);
                bool is_batch = app.selected_batch;

                ImGui::TableNextRow(ImGuiTableRowFlags_None, row_h);
                ImGui::PushID(row);

                // Column 0: App icon + Program name + full-row selectable + hover/batch accent + badge
                ImGui::TableNextColumn();
                ImVec2 cell_pos = ImGui::GetCursorScreenPos();
                float col_w = ImGui::GetColumnWidth();

                float& hover_t = row_hover_anim_[app.id];
                ImGuiSelectableFlags sel_flags =
                    ImGuiSelectableFlags_SpanAllColumns |
                    ImGuiSelectableFlags_AllowOverlap;

                if (is_batch && !is_selected) {
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, color_to_u32(ImVec4(acc.x, acc.y, acc.z, 0.12f)));
                }

                if (ImGui::Selectable("##row", is_selected, sel_flags, ImVec2(0.0f, row_h))) {
                    if (ImGui::GetIO().KeyCtrl) {
                        app.selected_batch = !app.selected_batch;
                    } else {
                        has_hunter_portable_ = false;
                        selected_id_ = is_selected ? "" : app.id;
                        if (!selected_id_.empty()) start_signature_check(app);
                    }
                }

                ImVec2 rmin = ImGui::GetItemRectMin();
                ImVec2 rmax = ImGui::GetItemRectMax();
                const float row_top = rmin.y;
                const float actual_row_h = rmax.y - rmin.y;
                const float text_y = std::floor(row_top + (actual_row_h - font_h) * 0.5f);

                bool hovered = ImGui::IsItemHovered();
                hover_t = exp_decay(hover_t, (hovered || is_selected || is_batch) ? 1.0f : 0.0f, 18.0f, dt);

                ImDrawList* dl = ImGui::GetWindowDrawList();
                if (hover_t > 0.01f) {
                    ImVec4 bar_col = (is_selected || is_batch)
                        ? acc
                        : ImVec4(acc.x, acc.y, acc.z, 0.55f * hover_t);
                    dl->AddRectFilled(
                        ImVec2(rmin.x + 1.0f, row_top + 4.0f),
                        ImVec2(rmin.x + 3.5f, rmax.y - 4.0f),
                        color_to_u32(bar_col),
                        2.0f
                    );
                }

                const float icon_sz = std::clamp(actual_row_h - 10.0f, 16.0f, 20.0f);
                const float icon_x = cell_pos.x + 8.0f;
                const float icon_y = std::floor(row_top + (actual_row_h - icon_sz) * 0.5f);
                ImTextureID app_tex = icons_ ? icons_->get_app_icon(app) : static_cast<ImTextureID>(0);
                if (app_tex != static_cast<ImTextureID>(0)) {
                    dl->AddImage(app_tex, ImVec2(icon_x, icon_y), ImVec2(icon_x + icon_sz, icon_y + icon_sz));
                }

                const float text_x = icon_x + icon_sz + 9.0f;
                const char* badge_text = nullptr;
                ImVec4 badge_col = acc;
                if (is_batch) {
                    badge_text = "BATCH";
                    badge_col = acc;
                } else if (app.is_orphan) {
                    badge_text = "ORPHAN";
                    badge_col = kDanger;
                } else if (app.hive == RegHive::StoreAppX) {
                    badge_text = "STORE";
                    badge_col = kPurple;
                } else if (app.hive == RegHive::GameLauncher) {
                    badge_text = "GAME";
                    badge_col = kCyan;
                }

                ImVec2 badge_sz(0.0f, 0.0f);
                float badge_reserve = 6.0f;
                if (badge_text) {
                    badge_sz = calc_badge_size(badge_text);
                    badge_reserve = badge_sz.x + 14.0f;
                }

                const float avail_name_w = (cell_pos.x + col_w) - text_x - badge_reserve;
                draw_clipped_text(dl, text_x, text_y, avail_name_w, color_to_u32(kTextPrimary), app.name);

                if (badge_text) {
                    ImVec2 name_sz = ImGui::CalcTextSize(app.name.c_str());
                    float drawn_w = std::min(name_sz.x, std::max(0.0f, avail_name_w));
                    float badge_x = std::min(text_x + drawn_w + 8.0f, cell_pos.x + col_w - badge_sz.x - 4.0f);
                    if (badge_x > text_x + 20.0f) {
                        float badge_y = std::floor(row_top + (actual_row_h - badge_sz.y) * 0.5f);
                        draw_pill_badge_at(dl, ImVec2(badge_x, badge_y), badge_text, badge_col);
                    }
                }

                if (ImGui::BeginPopupContextItem("##RowCtx")) {
                    has_hunter_portable_ = false;
                    selected_id_ = app.id;
                    start_signature_check(app);
                    if (ImGui::MenuItem("Uninstall")) {
                        request_uninstall(app, false);
                    }
                    if (!app.quiet_uninstall_string.empty() && ImGui::MenuItem("Quiet Uninstall")) {
                        request_uninstall(app, true);
                    }
                    if (app.hive != RegHive::StoreAppX && ImGui::MenuItem("Force Removal (Deep Scan)")) {
                        request_force_remove(app);
                    }
                    if (ImGui::MenuItem(app.selected_batch ? "Remove from Batch" : "Add to Batch (Ctrl+Click)")) {
                        app.selected_batch = !app.selected_batch;
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem("Open Install Folder", nullptr, false, !app.install_location.empty())) {
                        if (!open_install_folder(app)) push_toast("Install folder does not exist.", kWarning);
                    }
                    if (app.hive != RegHive::StoreAppX && app.hive != RegHive::GameLauncher && ImGui::MenuItem("Jump to Registry Entry")) {
                        open_in_regedit(app.full_reg_path());
                    }
                    if (ImGui::MenuItem("Copy Uninstall Command", nullptr, false, !app.uninstall_string.empty())) {
                        ImGui::SetClipboardText(app.uninstall_string.c_str());
                        push_toast("Copied uninstall command to clipboard.", kSuccess);
                    }
                    if (ImGui::MenuItem("Search Online")) {
                        search_app_online(app);
                    }
                    ImGui::EndPopup();
                }

                // Column 1: Publisher (exact baseline + clean ellipsis clipping)
                ImGui::TableNextColumn();
                ImVec2 pub_pos = ImGui::GetCursorScreenPos();
                float pub_w = ImGui::GetColumnWidth();
                std::string pub_txt = app.publisher.empty() ? "-" : app.publisher;
                draw_clipped_text(dl, pub_pos.x, text_y, pub_w - 6.0f, color_to_u32(kTextMuted), pub_txt);

                // Column 2: Size (right-aligned + proportional micro-bar)
                ImGui::TableNextColumn();
                ImVec2 s_pos = ImGui::GetCursorScreenPos();
                float s_col_w = ImGui::GetColumnWidth();
                std::string size_str = format_size_kb(app.estimated_size_kb);
                ImVec2 size_sz = ImGui::CalcTextSize(size_str.c_str());
                float size_x = std::max(s_pos.x, s_pos.x + s_col_w - size_sz.x - 4.0f);

                if (app.estimated_size_kb > 0) {
                    float frac = std::clamp(
                        std::sqrt(static_cast<float>(app.estimated_size_kb) / static_cast<float>(max_shown_size_kb_)),
                        0.06f, 1.0f
                    );
                    ImVec4 bar_tint = (app.estimated_size_kb >= 512000)
                        ? ImVec4(kWarning.x, kWarning.y, kWarning.z, 0.24f)
                        : ImVec4(acc.x, acc.y, acc.z, 0.20f);
                    float bar_w = std::max(4.0f, (s_col_w - 8.0f) * frac);
                    float bar_right = s_pos.x + s_col_w - 4.0f;
                    dl->AddRectFilled(
                        ImVec2(bar_right - bar_w, rmax.y - 4.0f),
                        ImVec2(bar_right, rmax.y - 2.0f),
                        color_to_u32(bar_tint),
                        1.0f
                    );
                }
                ImVec4 size_col = (app.estimated_size_kb >= 512000) ? kWarning : kTextPrimary;
                dl->AddText(ImVec2(size_x, text_y), color_to_u32(size_col), size_str.c_str());

                // Column 3: Install Date (right-aligned, exact baseline)
                ImGui::TableNextColumn();
                ImVec2 d_pos = ImGui::GetCursorScreenPos();
                float d_col_w = ImGui::GetColumnWidth();
                std::string date_str = format_install_date(app.install_date);
                ImVec2 date_sz = ImGui::CalcTextSize(date_str.c_str());
                float date_x = std::max(d_pos.x, d_pos.x + d_col_w - date_sz.x - 4.0f);
                dl->AddText(ImVec2(date_x, text_y), color_to_u32(kTextMuted), date_str.c_str());

                ImGui::PopID();
            }
        }

        ImGui::EndTable();
    }
    ImGui::PopStyleVar();

    ImGui::EndChild();
}
void AppUI::draw_details_drawer(float drawer_width, float bottom_reserve) {
    const InstalledApp* sel = nullptr;
    if (has_hunter_portable_ && hunter_portable_app_.id == selected_id_) {
        sel = &hunter_portable_app_;
    } else {
        for (const auto& a : apps_) {
            if (a.id == selected_id_) {
                sel = &a;
                break;
            }
        }
    }

    float h = std::max(120.0f, ImGui::GetContentRegionAvail().y - bottom_reserve);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, std::clamp(drawer_spring_.value, 0.0f, 1.0f));
    ImGui::BeginChild("##DetailsDrawer", ImVec2(drawer_width, h), ImGuiChildFlags_Borders);
    if (!sel) {
        ImGui::EndChild();
        ImGui::PopStyleVar();
        return;
    }

    start_signature_check(*sel);

    ImTextureID sel_tex = icons_ ? icons_->get_app_icon(*sel) : static_cast<ImTextureID>(0);
    if (sel_tex != static_cast<ImTextureID>(0)) {
        ImVec2 ip = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddImage(sel_tex, ip, ImVec2(ip.x + 32.0f, ip.y + 32.0f));
        ImGui::Dummy(ImVec2(32.0f, 32.0f));
        ImGui::SameLine(0.0f, 10.0f);
    }
    float avail_w = ImGui::GetContentRegionAvail().x;
    ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + std::max(60.0f, avail_w - 28.0f));
    ImGui::TextColored(kTextPrimary, "%s", sel->name.c_str());
    ImGui::PopTextWrapPos();

    ImGui::SameLine(ImGui::GetWindowWidth() - 32.0f);
    if (ImGui::Button("x##CloseDrawer", ImVec2(22.0f, 22.0f))) {
        selected_id_.clear();
        has_hunter_portable_ = false;
    }

    if (!sel->publisher.empty()) {
        ImGui::TextColored(kTextMuted, "%s", sel->publisher.c_str());
    }

    // Digital Signature badge
    auto sig_it = sig_cache_.find(sel->id);
    if (sig_it != sig_cache_.end()) {
        ImVec4 sig_col = sig_it->second.valid ? kSuccess : kTextMuted;
        ImGui::TextColored(sig_col, "%s", sig_it->second.status.c_str());
    } else if (sig_checking_id_ == sel->id) {
        ImGui::TextColored(kTextDim, "Verifying signature...");
    }

    ImGui::Spacing();

    const ImVec4 acc = accent_color();
    float btn_w = ImGui::GetContentRegionAvail().x;
    if (!has_hunter_portable_) {
        ImGui::PushStyleColor(ImGuiCol_Button, acc);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, accent_hover_color());
        if (ImGui::Button("Uninstall", ImVec2(btn_w, 30.0f))) {
            request_uninstall(*sel, false);
        }
        ImGui::PopStyleColor(2);
    }

    if (sel->hive != RegHive::StoreAppX) {
        float half_w = (btn_w - 7.0f) * 0.5f;
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(kDanger.x, kDanger.y, kDanger.z, 0.22f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(kDanger.x, kDanger.y, kDanger.z, 0.38f));
        if (ImGui::Button("Force Remove", ImVec2(half_w, 28.0f))) {
            request_force_remove(*sel);
        }
        ImGui::PopStyleColor(2);

        ImGui::SameLine();
        if (ImGui::Button("Scan Leftovers", ImVec2(half_w, 28.0f))) {
            start_leftover_scan(*sel, false);
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    if (ImGui::BeginTable("##MetaGrid", 2, ImGuiTableFlags_SizingStretchSame)) {
        auto meta_cell = [](const char* k, const std::string& v) {
            ImGui::TableNextColumn();
            ImGui::TextColored(kTextDim, "%s", k);
            ImGui::TextColored(kTextPrimary, "%s", v.empty() ? "-" : v.c_str());
        };
        ImGui::TableNextRow();
        meta_cell("Version", sel->version);
        meta_cell("Type", sel->hive_label());

        ImGui::TableNextRow();
        meta_cell(sel->size_from_disk ? "Size (disk)" : "Size", format_size_kb(sel->estimated_size_kb));
        meta_cell("Installed", format_install_date(sel->install_date));
        ImGui::EndTable();
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::TextColored(kTextDim, "Install Folder");
    ImGui::TextWrapped("%s", sel->install_location.empty() ? "-" : sel->install_location.c_str());
    ImGui::Spacing();

    ImGui::TextColored(kTextDim, "Registry / Package");
    ImGui::TextWrapped("%s", sel->full_reg_path().c_str());
    ImGui::Spacing();

    float half_w = (btn_w - 7.0f) * 0.5f;
    bool can_reg = (sel->hive != RegHive::StoreAppX && sel->hive != RegHive::GameLauncher && !has_hunter_portable_);
    if (!sel->install_location.empty() && ImGui::Button("Open Folder", ImVec2(can_reg ? half_w : btn_w, 26.0f))) {
        if (!open_install_folder(*sel)) push_toast("Folder not found on disk.", kWarning);
    }
    if (!sel->install_location.empty() && can_reg) ImGui::SameLine();
    if (can_reg && ImGui::Button("Regedit", ImVec2(sel->install_location.empty() ? btn_w : half_w, 26.0f))) {
        open_in_regedit(sel->full_reg_path());
    }

    ImGui::EndChild();
    ImGui::PopStyleVar();
}

void AppUI::draw_batch_bar(float batch_bar_height) {
    const ImVec4 acc = accent_color();
    int selected = count_batch_selected();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kBgElevated);
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(acc.x, acc.y, acc.z, 0.55f));
    ImGui::BeginChild("##BatchBar", ImVec2(0.0f, batch_bar_height), ImGuiChildFlags_Borders);

    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(kTextPrimary, "%d selected", selected);
    ImGui::SameLine(0.0f, 16.0f);
    if (ImGui::Checkbox("Quiet mode (try silent flags)", &settings_.quiet_batch)) {
        persist_settings();
    }

    float right_x = ImGui::GetWindowWidth() - 246.0f;
    if (right_x > 340.0f) ImGui::SameLine(right_x);

    ImGui::PushStyleColor(ImGuiCol_Button, kDanger);
    if (ImGui::Button("Uninstall Selected", ImVec2(142.0f, 26.0f))) {
        start_batch_uninstall();
    }
    ImGui::PopStyleColor();

    ImGui::SameLine();
    if (ImGui::Button("Clear", ImVec2(76.0f, 26.0f))) {
        for (auto& a : apps_) a.selected_batch = false;
    }

    ImGui::EndChild();
    ImGui::PopStyleColor(2);
}

void AppUI::draw_startup_view(float bottom_reserve) {
    float h = std::max(120.0f, ImGui::GetContentRegionAvail().y - bottom_reserve);
    ImGui::BeginChild("##StartupCard", ImVec2(0.0f, h), ImGuiChildFlags_Borders);

    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(kTextPrimary, "Windows Startup Entries (%zu)", startup_items_.size());
    ImGui::SameLine();
    ImGui::TextColored(kTextMuted, "  Toggle checkboxes to enable/disable on logon.");

    ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerH;
    if (ImGui::BeginTable("##StartupTable", 5, flags)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("On",       ImGuiTableColumnFlags_WidthFixed, 34.0f);
        ImGui::TableSetupColumn("Name",     ImGuiTableColumnFlags_WidthStretch, 0.24f);
        ImGui::TableSetupColumn("Location", ImGuiTableColumnFlags_WidthFixed, 120.0f);
        ImGui::TableSetupColumn("Command",  ImGuiTableColumnFlags_WidthStretch, 0.56f);
        ImGui::TableSetupColumn("Action",   ImGuiTableColumnFlags_WidthFixed, 68.0f);
        ImGui::TableHeadersRow();

        int delete_idx = -1;
        for (size_t i = 0; i < startup_items_.size(); ++i) {
            auto& item = startup_items_[i];
            if (search_buf_[0] != '\0' && !icontains(item.name, search_buf_) && !icontains(item.command, search_buf_)) {
                continue;
            }
            ImGui::TableNextRow();
            ImGui::PushID(static_cast<int>(i));

            ImGui::TableNextColumn();
            bool en = item.enabled;
            if (ImGui::Checkbox("##en", &en)) {
                if (set_startup_item_enabled(item, en)) {
                    push_toast((en ? "Enabled startup: " : "Disabled startup: ") + item.name, kSuccess);
                } else {
                    push_toast("Failed to toggle startup entry (try Admin).", kDanger);
                }
            }

            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(item.enabled ? kTextPrimary : kTextDim, "%s", item.name.c_str());

            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(kTextMuted, "%s", item.location_label.c_str());

            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(kTextMuted, "%s", item.command.c_str());

            ImGui::TableNextColumn();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(kDanger.x, kDanger.y, kDanger.z, 0.22f));
            if (ImGui::Button("Delete", ImVec2(58.0f, 0.0f))) {
                delete_idx = static_cast<int>(i);
            }
            ImGui::PopStyleColor();

            ImGui::PopID();
        }

        if (delete_idx >= 0) {
            const auto& target = startup_items_[delete_idx];
            if (delete_startup_item(target)) {
                append_history("Delete Startup", target.name, 0);
                push_toast("Removed startup entry: " + target.name, kSuccess);
                startup_items_.erase(startup_items_.begin() + delete_idx);
            } else {
                push_toast("Could not delete startup entry (try Admin).", kDanger);
            }
        }

        ImGui::EndTable();
    }

    ImGui::EndChild();
}

void AppUI::draw_junk_view(float dt, float bottom_reserve) {
    const ImVec4 acc = accent_color();
    float h = std::max(120.0f, ImGui::GetContentRegionAvail().y - bottom_reserve);
    ImGui::BeginChild("##JunkCard", ImVec2(0.0f, h), ImGuiChildFlags_Borders);

    ImGui::PushStyleColor(ImGuiCol_Button, acc);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, accent_hover_color());
    if (is_scanning_junk_) {
        ImGui::BeginDisabled();
        ImGui::Button("Scanning...", ImVec2(140.0f, 28.0f));
        ImGui::EndDisabled();
    } else if (ImGui::Button("Scan Junk Now", ImVec2(140.0f, 28.0f))) {
        start_junk_scan();
    }
    ImGui::PopStyleColor(2);

    ImGui::SameLine();
    int sel_count = 0;
    for (const auto& j : junk_items_) if (j.selected) ++sel_count;

    if (!is_scanning_junk_ && sel_count > 0) {
        ImGui::PushStyleColor(ImGuiCol_Button, kDanger);
        char btn_lbl[48];
        std::snprintf(btn_lbl, sizeof(btn_lbl), "Clean Selected (%d)", sel_count);
        if (ImGui::Button(btn_lbl, ImVec2(150.0f, 28.0f))) {
            CleanReport rep = delete_junk_items(junk_items_, settings_.use_recycle_bin);
            char msg[128];
            std::snprintf(msg, sizeof(msg), "Cleaned %d junk items (%d failed).", rep.deleted_count, rep.failed_count);
            push_toast(msg, rep.failed_count == 0 ? kSuccess : kWarning);
            append_history("Junk Sweep", std::to_string(rep.deleted_count) + " items", 0);
            refresh_history();
            start_junk_scan();
        }
        ImGui::PopStyleColor();
        ImGui::SameLine();
    }

    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(kTextMuted, "Finds empty folders in Program Files / AppData and dead .lnk shortcuts.");

    if (is_scanning_junk_) {
        float target = junk_progress_.fraction.load();
        junk_bar_anim_ = exp_decay(junk_bar_anim_, target, 12.0f, dt);
        ImGui::ProgressBar(junk_bar_anim_, ImVec2(-1.0f, 18.0f));
        if (ImGui::Button("Cancel Scan")) junk_progress_.cancel.store(true);
    } else {
        ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerH;
        if (ImGui::BeginTable("##JunkTable", 4, flags)) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("##Sel",  ImGuiTableColumnFlags_WidthFixed, 28.0f);
            ImGui::TableSetupColumn("Type",   ImGuiTableColumnFlags_WidthFixed, 92.0f);
            ImGui::TableSetupColumn("Path",   ImGuiTableColumnFlags_WidthStretch, 0.62f);
            ImGui::TableSetupColumn("Detail", ImGuiTableColumnFlags_WidthStretch, 0.38f);
            ImGui::TableHeadersRow();

            for (size_t i = 0; i < junk_items_.size(); ++i) {
                auto& item = junk_items_[i];
                ImGui::TableNextRow();
                ImGui::PushID(static_cast<int>(i));

                ImGui::TableNextColumn();
                ImGui::Checkbox("##jsel", &item.selected);

                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                bool is_dir = (item.kind == JunkKind::EmptyDirectory);
                ImGui::TextColored(is_dir ? acc : kWarning, "%s", is_dir ? "[EMPTY DIR]" : "[DEAD LNK]");

                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(item.path.c_str());

                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(kTextMuted, "%s", item.detail.c_str());

                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }

    ImGui::EndChild();
}

void AppUI::draw_history_view(float bottom_reserve) {
    float h = std::max(120.0f, ImGui::GetContentRegionAvail().y - bottom_reserve);
    ImGui::BeginChild("##HistoryCard", ImVec2(0.0f, h), ImGuiChildFlags_Borders);

    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(kTextPrimary, "Uninstall & Cleanup History (%zu entries)", history_.size());
    ImGui::SameLine();
    ImGui::TextColored(kTextMuted, "  Registry keys deleted during leftover cleanup are backed up automatically.");

    ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerH;
    if (ImGui::BeginTable("##HistTable", 5, flags)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Time",   ImGuiTableColumnFlags_WidthFixed, 146.0f);
        ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthFixed, 128.0f);
        ImGui::TableSetupColumn("Target", ImGuiTableColumnFlags_WidthStretch, 0.60f);
        ImGui::TableSetupColumn("Freed",  ImGuiTableColumnFlags_WidthFixed, 92.0f);
        ImGui::TableSetupColumn("Undo",   ImGuiTableColumnFlags_WidthFixed, 102.0f);
        ImGui::TableHeadersRow();

        for (size_t i = 0; i < history_.size(); ++i) {
            const auto& e = history_[i];
            ImGui::TableNextRow();
            ImGui::PushID(static_cast<int>(i));

            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(kTextMuted, "%s", e.timestamp.c_str());

            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(accent_color(), "%s", e.action.c_str());

            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(e.target.c_str());

            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(format_size_bytes(e.freed_bytes).c_str());

            ImGui::TableNextColumn();
            if (!e.backup_path.empty()) {
                if (ImGui::Button("Restore .reg", ImVec2(92.0f, 0.0f))) {
                    if (restore_registry_backup(e.backup_path)) {
                        push_toast("Registry backup restored.", kSuccess);
                        refresh_apps_async();
                    } else {
                        push_toast("Could not restore backup file.", kDanger);
                    }
                }
            } else {
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(kTextDim, "-");
            }

            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    ImGui::EndChild();
}

void AppUI::draw_status_bar() {
    ImGui::Spacing();
    ImGui::TextColored(kTextDim, "Ctrl+F Search  |  F5 Refresh  |  Ctrl+Click Batch  |  Del Uninstall");

    char size_status[64]{};
    const char* right_txt = "Ready";
    ImVec4 right_col = kTextDim;
    if (hunter_active_) {
        right_txt = "Hunter Mode: awaiting click...";
        right_col = kWarning;
    } else if (is_refreshing_) {
        right_txt = "Scanning registry & launchers...";
        right_col = accent_color();
    } else if (active_uninstall_proc_) {
        right_txt = "Uninstaller active...";
        right_col = accent_color();
    } else if (size_scanner_.is_running()) {
        std::snprintf(size_status, sizeof(size_status), "Sizing folders (%d/%d)...",
                      size_scanner_.completed_count(), size_scanner_.total_count());
        right_txt = size_status;
        right_col = accent_color();
    }
    float rw = ImGui::CalcTextSize(right_txt).x;
    float rx = ImGui::GetWindowWidth() - rw - 14.0f;
    if (rx > 430.0f) {
        ImGui::SameLine(rx);
        ImGui::TextColored(right_col, "%s", right_txt);
    }
}

void AppUI::draw_proc_blocker_modal() {
    if (proc_blocker_open_) {
        ImGui::OpenPopup("Running Processes Detected");
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(540.0f, 300.0f), ImGuiCond_Appearing);

    if (ImGui::BeginPopupModal("Running Processes Detected", &proc_blocker_open_, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse)) {
        ImGui::TextWrapped("%s currently has %zu running process(es) inside its install folder. Closing them prevents locked-file errors.",
                           pending_action_app_.name.c_str(), blocking_procs_.size());
        ImGui::Spacing();

        ImGui::BeginChild("##ProcList", ImVec2(0.0f, -46.0f), ImGuiChildFlags_Borders);
        for (const auto& p : blocking_procs_) {
            ImGui::BulletText("%s  (PID %lu)", p.name.c_str(), static_cast<unsigned long>(p.pid));
        }
        ImGui::EndChild();

        ImGui::Spacing();
        auto proceed = [&]() {
            proc_blocker_open_ = false;
            ImGui::CloseCurrentPopup();
            if (pending_action_kind_ == PendingActionKind::ForceRemove) {
                start_leftover_scan(pending_action_app_, true);
            } else {
                execute_uninstall(pending_action_app_, pending_action_kind_ == PendingActionKind::QuietUninstall);
            }
            pending_action_kind_ = PendingActionKind::None;
        };

        ImGui::PushStyleColor(ImGuiCol_Button, kDanger);
        if (ImGui::Button("Kill & Continue", ImVec2(140.0f, 28.0f))) {
            std::vector<DWORD> pids;
            for (const auto& p : blocking_procs_) pids.push_back(p.pid);
            int killed = kill_processes(pids);
            push_toast("Terminated " + std::to_string(killed) + " process(es).", kWarning);
            proceed();
        }
        ImGui::PopStyleColor();

        ImGui::SameLine();
        if (ImGui::Button("Continue Anyway", ImVec2(130.0f, 28.0f))) {
            proceed();
        }

        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(80.0f, 28.0f))) {
            proc_blocker_open_ = false;
            pending_action_kind_ = PendingActionKind::None;
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
}

void AppUI::draw_leftover_modal(float dt) {
    if (leftover_modal_open_) {
        ImGui::OpenPopup("Leftover Scan");
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(720.0f, 460.0f), ImGuiCond_Appearing);

    if (ImGui::BeginPopupModal("Leftover Scan", &leftover_modal_open_, ImGuiWindowFlags_NoCollapse)) {
        ImGui::Text("Target: %s", scan_target_app_.name.c_str());
        ImGui::Spacing();

        if (is_scanning_leftovers_) {
            float target = scan_progress_.fraction.load();
            scan_bar_anim_ = exp_decay(scan_bar_anim_, target, 10.0f, dt);
            ImGui::ProgressBar(scan_bar_anim_, ImVec2(-1.0f, 20.0f));
            ImGui::TextColored(kTextMuted, "Scanning files, registry, services & tasks... (%d hits)", scan_progress_.found_count.load());
            if (ImGui::Button("Cancel Scan")) scan_progress_.cancel.store(true);
        } else {
            uint64_t selected_bytes = 0;
            int selected_count = 0;
            for (const auto& item : leftovers_) {
                if (item.selected) {
                    ++selected_count;
                    selected_bytes += item.size_bytes;
                }
            }

            ImGui::TextColored(kTextMuted, "Found %zu items (%d selected, %s)  |  Registry keys auto-backed up",
                               leftovers_.size(), selected_count, format_size_bytes(selected_bytes).c_str());

            ImGui::BeginChild("##LeftoverList", ImVec2(0.0f, -66.0f), ImGuiChildFlags_Borders);
            for (size_t i = 0; i < leftovers_.size(); ++i) {
                auto& item = leftovers_[i];
                ImGui::PushID(static_cast<int>(i));
                ImGui::Checkbox("##sel", &item.selected);
                ImGui::SameLine();

                const char* tag = "[FILE]";
                ImVec4 tag_col = accent_color();
                switch (item.kind) {
                    case LeftoverKind::Directory:     tag = "[DIR]";  tag_col = accent_color(); break;
                    case LeftoverKind::File:          tag = "[FILE]"; tag_col = accent_color(); break;
                    case LeftoverKind::RegistryKey:   tag = "[REG]";  tag_col = kWarning;       break;
                    case LeftoverKind::Service:       tag = "[SVC]";  tag_col = kDanger;        break;
                    case LeftoverKind::ScheduledTask: tag = "[TASK]"; tag_col = kPurple;        break;
                }

                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(tag_col, "%s", tag);
                ImGui::SameLine();
                ImGui::TextUnformatted(item.path.c_str());
                if (item.size_bytes > 0) {
                    ImGui::SameLine();
                    ImGui::TextColored(kTextMuted, "(%s)", format_size_bytes(item.size_bytes).c_str());
                }
                ImGui::PopID();
            }
            if (leftovers_.empty()) {
                ImGui::TextColored(kSuccess, "Clean. No leftover files, registry keys, services, or tasks detected.");
            }
            ImGui::EndChild();

            ImGui::Spacing();
            if (ImGui::Checkbox("Move files to Recycle Bin (safer)", &settings_.use_recycle_bin)) {
                persist_settings();
            }

            if (selected_count > 0) {
                ImGui::PushStyleColor(ImGuiCol_Button, kDanger);
                if (ImGui::Button("Remove Selected")) {
                    CleanReport rep = delete_leftovers(leftovers_, settings_.use_recycle_bin);
                    char buf[160];
                    std::snprintf(buf, sizeof(buf), "Removed %d items (%s), %d failed.",
                                  rep.deleted_count, format_size_bytes(rep.freed_bytes).c_str(), rep.failed_count);
                    push_toast(buf, rep.failed_count == 0 ? kSuccess : kWarning);
                    append_history("Leftover Clean", scan_target_app_.name, rep.freed_bytes, rep.backup_reg_path);
                    refresh_history();
                    leftover_modal_open_ = false;
                    ImGui::CloseCurrentPopup();
                    refresh_apps_async();
                }
                ImGui::PopStyleColor();
                ImGui::SameLine();
            }

            if (ImGui::Button("Close")) {
                leftover_modal_open_ = false;
                ImGui::CloseCurrentPopup();
            }
        }

        ImGui::EndPopup();
    } else if (!leftover_modal_open_ && is_scanning_leftovers_) {
        scan_progress_.cancel.store(true);
    }
}

void AppUI::draw_settings_modal() {
    if (settings_modal_open_) {
        ImGui::OpenPopup("SweepBai Settings");
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(430.0f, 290.0f), ImGuiCond_Appearing);

    if (ImGui::BeginPopupModal("SweepBai Settings", &settings_modal_open_, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse)) {
        ImGui::TextColored(kTextMuted, "Portable settings are saved to sweepbai.ini next to the .exe.");
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        bool changed = false;
        if (ImGui::Checkbox("Compact row density", &settings_.compact_density)) changed = true;
        if (ImGui::Checkbox("Move deleted leftovers to Recycle Bin by default", &settings_.use_recycle_bin)) changed = true;
        if (ImGui::Checkbox("Quiet batch uninstall (auto-apply silent flags)", &settings_.quiet_batch)) changed = true;

        ImGui::Spacing();
        ImGui::TextColored(kTextPrimary, "Accent Color");
        for (int i = 0; i < 5; ++i) {
            if (i > 0) ImGui::SameLine();
            bool active = (settings_.accent_preset == i);
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(kAccentPresets[i].x, kAccentPresets[i].y, kAccentPresets[i].z, active ? 0.90f : 0.25f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kAccentPresets[i]);
            if (ImGui::Button(kAccentNames[i], ImVec2(72.0f, 26.0f))) {
                settings_.accent_preset = i;
                changed = true;
            }
            ImGui::PopStyleColor(2);
        }

        if (changed) {
            apply_theme(dpi_scale_);
            persist_settings();
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (ImGui::Button("Close", ImVec2(90.0f, 28.0f))) {
            settings_modal_open_ = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void AppUI::draw_about_modal() {
    if (about_modal_open_) {
        ImGui::OpenPopup("About SweepBai");
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(460.0f, 340.0f), ImGuiCond_Appearing);

    if (ImGui::BeginPopupModal("About SweepBai", &about_modal_open_, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse)) {
        ImVec2 emb_pos = ImGui::GetCursorScreenPos();
        ImTextureID brand_tex = icons_ ? icons_->brand_icon() : static_cast<ImTextureID>(0);
        if (brand_tex != static_cast<ImTextureID>(0)) {
            ImGui::GetWindowDrawList()->AddImage(brand_tex, emb_pos, ImVec2(emb_pos.x + 44.0f, emb_pos.y + 44.0f));
        } else {
            draw_app_emblem(ImGui::GetWindowDrawList(), emb_pos, 44.0f, accent_color());
        }
        ImGui::Dummy(ImVec2(44.0f, 44.0f));

        ImGui::SameLine(0.0f, 12.0f);
        ImGui::BeginGroup();
        ImGui::TextColored(kTextPrimary, "SweepBai Uninstaller");
        ImGui::TextColored(accent_color(), "Version %s  (Windows x64 Native)", kAppVersion);
        ImGui::TextColored(kTextMuted, "Developed by leebayouk");
        ImGui::EndGroup();

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::TextWrapped(
            "SweepBai is a lightweight, portable Windows uninstaller and cleanup suite "
            "built for speed, safety, and zero runtime bloat."
        );

        ImGui::Spacing();
        ImGui::BulletText("Win32, Store (AppX), Steam & Epic game detection");
        ImGui::BulletText("Hunter Mode, Process Killer & Authenticode verification");
        ImGui::BulletText("Leftover files, registry (.reg backup), services & tasks");
        ImGui::BulletText("Startup Manager, Junk Sweeper & SHA-256 auto-updater");

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        std::string repo_url = "https://github.com/" + std::string(kGithubRepo);
        std::string rel_url = repo_url + "/releases";

        ImGui::PushStyleColor(ImGuiCol_Button, accent_color());
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, accent_hover_color());
        if (ImGui::Button("GitHub Repo", ImVec2(114.0f, 28.0f))) open_url(repo_url);
        ImGui::PopStyleColor(2);

        ImGui::SameLine();
        if (ImGui::Button("Releases", ImVec2(98.0f, 28.0f))) open_url(rel_url);

        float close_x = ImGui::GetWindowWidth() - 96.0f;
        if (close_x > 240.0f) ImGui::SameLine(close_x);
        if (ImGui::Button("Close", ImVec2(82.0f, 28.0f))) {
            about_modal_open_ = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
}

void AppUI::draw_toasts(float dt) {
    if (toasts_.empty()) return;

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    float y = vp->Pos.y + vp->Size.y - 34.0f;

    for (int i = static_cast<int>(toasts_.size()) - 1; i >= 0; --i) {
        Toast& t = toasts_[i];
        t.age += dt;
        float target = (t.age < t.lifetime - 0.35f) ? 1.0f : 0.0f;
        t.anim.step(target, 300.0f, 26.0f, dt);

        float a = std::clamp(t.anim.value, 0.0f, 1.0f);
        ImVec2 text_sz = ImGui::CalcTextSize(t.message.c_str());
        float pad_x = 14.0f;
        float pad_y = 8.0f;
        float box_w = text_sz.x + pad_x * 2.0f + 6.0f;
        float box_h = text_sz.y + pad_y * 2.0f;

        float x = vp->Pos.x + vp->Size.x - 16.0f - box_w + (1.0f - t.anim.value) * 38.0f;
        y -= box_h;

        ImVec4 bg = kBgElevated;
        bg.w = 0.96f * a;
        ImVec4 border = t.accent;
        border.w = 0.85f * a;
        ImVec4 txt = kTextPrimary;
        txt.w = a;

        dl->AddRectFilled(ImVec2(x, y), ImVec2(x + box_w, y + box_h), color_to_u32(bg), 6.0f);
        dl->AddRectFilled(ImVec2(x, y), ImVec2(x + 3.5f, y + box_h), color_to_u32(border), 6.0f);
        dl->AddRect(ImVec2(x, y), ImVec2(x + box_w, y + box_h), color_to_u32(ImVec4(kBorder.x, kBorder.y, kBorder.z, 0.6f * a)), 6.0f);
        dl->AddText(ImVec2(x + pad_x + 4.0f, y + pad_y), color_to_u32(txt), t.message.c_str());

        y -= 6.0f;
    }

    toasts_.erase(
        std::remove_if(toasts_.begin(), toasts_.end(), [](const Toast& t) {
            return t.age >= t.lifetime && t.anim.value < 0.02f;
        }),
        toasts_.end()
    );
}

} // namespace sb
