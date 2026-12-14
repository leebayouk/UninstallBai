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
constexpr ImVec4 kAccent      = { 0.247f, 0.525f, 0.980f, 1.0f };
constexpr ImVec4 kAccentHover = { 0.345f, 0.604f, 0.996f, 1.0f };
constexpr ImVec4 kDanger      = { 0.914f, 0.286f, 0.325f, 1.0f };
constexpr ImVec4 kSuccess     = { 0.176f, 0.796f, 0.522f, 1.0f };
constexpr ImVec4 kWarning     = { 0.957f, 0.690f, 0.227f, 1.0f };
constexpr ImVec4 kPurple      = { 0.612f, 0.447f, 0.973f, 1.0f };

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

void draw_app_emblem(ImDrawList* dl, ImVec2 pos, float size) {
    ImVec2 pmax(pos.x + size, pos.y + size);
    float rad = size * 0.24f;
    dl->AddRectFilled(pos, pmax, color_to_u32(ImVec4(0.082f, 0.114f, 0.176f, 1.0f)), rad);
    dl->AddRect(pos, pmax, color_to_u32(ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.85f)), rad, 0, 1.3f);

    float stroke = std::max(1.6f, size * 0.11f);
    dl->AddLine(
        ImVec2(pos.x + size * 0.25f, pos.y + size * 0.31f),
        ImVec2(pos.x + size * 0.73f, pos.y + size * 0.31f),
        color_to_u32(kAccent), stroke
    );
    dl->AddLine(
        ImVec2(pos.x + size * 0.25f, pos.y + size * 0.46f),
        ImVec2(pos.x + size * 0.75f, pos.y + size * 0.56f),
        color_to_u32(ImVec4(0.38f, 0.69f, 1.0f, 1.0f)), stroke
    );
    dl->AddLine(
        ImVec2(pos.x + size * 0.27f, pos.y + size * 0.70f),
        ImVec2(pos.x + size * 0.75f, pos.y + size * 0.70f),
        color_to_u32(kSuccess), stroke
    );
}

ImVec2 calc_badge_size(const char* text) {
    ImVec2 sz = ImGui::CalcTextSize(text);
    return ImVec2(sz.x + 10.0f, sz.y + 2.0f);
}

void draw_pill_badge_at(ImDrawList* dl, ImVec2 pos, const char* text, const ImVec4& tint) {
    ImVec2 sz = ImGui::CalcTextSize(text);
    ImVec4 bg(tint.x, tint.y, tint.z, 0.15f);
    ImVec4 bd(tint.x, tint.y, tint.z, 0.45f);
    float pad_x = 5.0f;
    float pad_y = 1.0f;
    ImVec2 pmin(pos.x, pos.y);
    ImVec2 pmax(pos.x + sz.x + pad_x * 2.0f, pos.y + sz.y + pad_y * 2.0f);
    dl->AddRectFilled(pmin, pmax, color_to_u32(bg), 4.0f);
    dl->AddRect(pmin, pmax, color_to_u32(bd), 4.0f);
    dl->AddText(ImVec2(pmin.x + pad_x, pmin.y + pad_y), color_to_u32(tint), text);
}

} // namespace

AppUI::AppUI() {
    cleanup_previous_update_files();
    refresh_apps_async();
    check_updates_async(false);
}

AppUI::~AppUI() {
    size_scanner_.stop();
    scan_progress_.cancel.store(true);
    update_dl_progress_.cancel.store(true);
    if (active_uninstall_proc_) {
        CloseHandle(active_uninstall_proc_);
        active_uninstall_proc_ = nullptr;
    }
}

void AppUI::apply_theme(float dpi_scale) {
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();

    s.WindowRounding      = 0.0f;
    s.ChildRounding       = 8.0f;
    s.FrameRounding       = 5.0f;
    s.PopupRounding       = 8.0f;
    s.ScrollbarRounding   = 5.0f;
    s.GrabRounding        = 5.0f;
    s.WindowPadding       = ImVec2(12.0f, 10.0f);
    s.FramePadding        = ImVec2(8.0f, 4.0f);
    s.ItemSpacing         = ImVec2(7.0f, 6.0f);
    s.CellPadding         = ImVec2(8.0f, 3.0f);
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
    c[ImGuiCol_ButtonActive]         = kAccent;
    c[ImGuiCol_Header]               = ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.18f);
    c[ImGuiCol_HeaderHovered]        = ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.24f);
    c[ImGuiCol_HeaderActive]         = ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.34f);
    c[ImGuiCol_TableHeaderBg]        = ImVec4(0.086f, 0.102f, 0.137f, 1.0f);
    c[ImGuiCol_TableRowBg]           = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TableRowBgAlt]        = ImVec4(1.0f, 1.0f, 1.0f, 0.015f);
    c[ImGuiCol_TableBorderLight]     = kBorderSoft;
    c[ImGuiCol_TableBorderStrong]    = kBorder;
    c[ImGuiCol_CheckMark]            = kAccent;
    c[ImGuiCol_ScrollbarBg]          = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab]        = ImVec4(0.26f, 0.30f, 0.38f, 0.65f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.36f, 0.41f, 0.50f, 0.85f);
    c[ImGuiCol_ScrollbarGrabActive]  = kAccent;

    s.ScaleAllSizes(dpi_scale);
}

void AppUI::refresh_apps_async() {
    if (is_refreshing_) return;
    is_refreshing_ = true;
    refresh_future_ = std::async(std::launch::async, []() {
        return scan_installed_apps();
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

void AppUI::start_uninstall(const InstalledApp& app, bool quiet) {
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
    if (proc) {
        active_uninstall_proc_ = proc;
        push_toast("Uninstalling " + app.name + "...", kAccent);
    } else {
        push_toast("Uninstaller launched for " + app.name, kAccent);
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
    start_uninstall(next, false);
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
    if (ImGui::IsKeyPressed(ImGuiKey_F5, false) && !is_refreshing_) {
        refresh_apps_async();
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !leftover_modal_open_ && !about_modal_open_) {
        if (search_buf_[0] != '\0') {
            search_buf_[0] = '\0';
            rebuild_filtered_indices();
        } else if (!selected_id_.empty()) {
            selected_id_.clear();
        }
    }
    if (!io.WantTextInput && !leftover_modal_open_ && !about_modal_open_ &&
        !selected_id_.empty() && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
        for (const auto& a : apps_) {
            if (a.id == selected_id_) {
                start_uninstall(a, false);
                break;
            }
        }
    }
}

void AppUI::poll_async_tasks() {
    if (is_refreshing_ && refresh_future_.valid() &&
        refresh_future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        apps_ = refresh_future_.get();
        is_refreshing_ = false;
        row_hover_anim_.clear();
        if (icons_) icons_->clear_entries();
        orphan_count_ = 0;
        store_count_ = 0;
        for (const auto& a : apps_) {
            if (a.is_orphan) ++orphan_count_;
            if (a.hive == RegHive::StoreAppX) ++store_count_;
        }
        rebuild_filtered_indices();
        size_scanner_.start(apps_);
    }

    {
        std::vector<SizeResult> size_updates;
        if (size_scanner_.poll_results(size_updates)) {
            std::unordered_map<std::string, uint64_t> by_id;
            by_id.reserve(size_updates.size());
            for (const auto& r : size_updates) {
                by_id[r.id] = r.size_kb;
            }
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

    if (is_checking_updates_ && update_check_future_.valid() &&
        update_check_future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        update_info_ = update_check_future_.get();
        is_checking_updates_ = false;
        if (update_info_.available) {
            update_banner_dismissed_ = false;
            push_toast("Update available: " + update_info_.latest_version, kAccent);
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
                start_uninstall(next, false);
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
    handle_shortcuts();

    bool animating = is_refreshing_ || is_scanning_leftovers_ || is_checking_updates_ ||
                     is_downloading_update_ || (active_uninstall_proc_ != nullptr) || !toasts_.empty();
    if (is_refreshing_ || is_downloading_update_) {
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

    bool show_banner = (update_info_.available && !update_banner_dismissed_) || is_downloading_update_;
    if (update_banner_spring_.step(show_banner ? 1.0f : 0.0f, 280.0f, 28.0f, dt)) {
        animating = true;
    }
    if (update_banner_spring_.value > 0.02f) {
        draw_update_banner(dt);
    }

    if (draw_filter_bar(dt)) {
        animating = true;
    }

    float target_drawer = selected_id_.empty() ? 0.0f : 1.0f;
    if (drawer_spring_.step(target_drawer, 300.0f, 30.0f, dt)) {
        animating = true;
    }

    int batch_count = count_batch_selected();
    if (batch_bar_spring_.step(batch_count > 0 ? 1.0f : 0.0f, 300.0f, 28.0f, dt)) {
        animating = true;
    }

    float batch_bar_h = 42.0f * std::clamp(batch_bar_spring_.value, 0.0f, 1.0f);
    float status_bar_h = 22.0f;
    float bottom_reserve = status_bar_h + 6.0f + (batch_bar_h > 4.0f ? (batch_bar_h + 6.0f) : 0.0f);

    float max_drawer_w = std::min(325.0f, ImGui::GetContentRegionAvail().x * 0.35f);
    float current_drawer_w = max_drawer_w * std::clamp(drawer_spring_.value, 0.0f, 1.0f);

    draw_app_table(dt, current_drawer_w, bottom_reserve);
    if (current_drawer_w > 8.0f) {
        ImGui::SameLine();
        draw_details_drawer(current_drawer_w, bottom_reserve);
    }

    if (batch_bar_h > 4.0f) {
        draw_batch_bar(batch_bar_h);
    }

    draw_status_bar();
    draw_leftover_modal(dt);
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
    float frame_h = ImGui::GetFrameHeight();
    float emblem_sz = std::max(20.0f, frame_h - 2.0f);
    ImVec2 emb_pos = ImGui::GetCursorScreenPos();
    emb_pos.y += (frame_h - emblem_sz) * 0.5f;
    ImTextureID brand_tex = icons_ ? icons_->brand_icon() : static_cast<ImTextureID>(0);
    if (brand_tex != static_cast<ImTextureID>(0)) {
        ImGui::GetWindowDrawList()->AddImage(
            brand_tex, emb_pos, ImVec2(emb_pos.x + emblem_sz, emb_pos.y + emblem_sz)
        );
    } else {
        draw_app_emblem(ImGui::GetWindowDrawList(), emb_pos, emblem_sz);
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
    draw_pill_badge_at(ImGui::GetWindowDrawList(), ver_pos, ver_lbl, kAccent);
    ImGui::Dummy(ImVec2(ver_sz.x, frame_h));

    float left_end = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
    float search_w = 215.0f;
    bool has_search = (search_buf_[0] != '\0');
    float clear_w = has_search ? 24.0f : 0.0f;
    float right_w = search_w + (has_search ? (clear_w + 4.0f) : 0.0f) + 7.0f + 72.0f + 7.0f + 72.0f + 7.0f + 68.0f + 7.0f + 58.0f;
    float target_x = ImGui::GetWindowWidth() - right_w - 12.0f;
    if (target_x > left_end + 12.0f) {
        ImGui::SameLine(target_x);
    } else {
        ImGui::SameLine();
    }

    if (focus_search_) {
        ImGui::SetKeyboardFocusHere();
        focus_search_ = false;
    }
    ImGui::SetNextItemWidth(search_w);
    if (ImGui::InputTextWithHint("##Search", "Search apps... (Ctrl+F)", search_buf_, sizeof(search_buf_))) {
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
    if (ImGui::Button("Export", ImVec2(72.0f, 0.0f))) {
        std::string saved;
        if (export_apps_csv(apps_, saved)) {
            push_toast("Exported to Desktop: SweepBai_Apps.csv", kSuccess);
        } else {
            push_toast("Export failed.", kDanger);
        }
    }

    ImGui::SameLine();
    if (is_checking_updates_) {
        ImGui::BeginDisabled();
        ImGui::Button("...", ImVec2(72.0f, 0.0f));
        ImGui::EndDisabled();
    } else if (ImGui::Button("Updates", ImVec2(72.0f, 0.0f))) {
        check_updates_async(true);
    }

    ImGui::SameLine();
    if (is_refreshing_) {
        ImGui::BeginDisabled();
        ImGui::Button("Scan...", ImVec2(68.0f, 0.0f));
        ImGui::EndDisabled();
    } else if (ImGui::Button("Refresh", ImVec2(68.0f, 0.0f))) {
        refresh_apps_async();
    }

    ImGui::SameLine();
    if (ImGui::Button("About", ImVec2(58.0f, 0.0f))) {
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
            dl->AddRectFilled(ImVec2(x0, pos.y), ImVec2(x1, pos.y + 2.0f), color_to_u32(kAccent), 2.0f);
        }
    }
}

void AppUI::draw_update_banner(float dt) {
    float h = 38.0f * std::clamp(update_banner_spring_.value, 0.0f, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.14f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.50f));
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
        ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kAccentHover);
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
    char store_lbl[48];
    char orphan_lbl[48];
    std::snprintf(store_lbl, sizeof(store_lbl), "Store (%d)", store_count_);
    std::snprintf(orphan_lbl, sizeof(orphan_lbl), "Orphans (%d)", orphan_count_);

    struct Pill { const char* label; AppFilter val; };
    const Pill pills[] = {
        { "All Apps",   AppFilter::All },
        { store_lbl,    AppFilter::Store },
        { "100MB+",     AppFilter::Large },
        { orphan_lbl,   AppFilter::Orphans },
        { "System",     AppFilter::System }
    };

    ImDrawList* dl = ImGui::GetWindowDrawList();
    float active_x = 0.0f;
    float active_w = 0.0f;
    float base_y = ImGui::GetCursorScreenPos().y;
    float pill_h = 26.0f;

    if (tab_pill_initialized_) {
        dl->AddRectFilled(
            ImVec2(tab_pill_x_.value, base_y),
            ImVec2(tab_pill_x_.value + tab_pill_w_.value, base_y + pill_h),
            color_to_u32(ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.22f)),
            5.0f
        );
        dl->AddRect(
            ImVec2(tab_pill_x_.value, base_y),
            ImVec2(tab_pill_x_.value + tab_pill_w_.value, base_y + pill_h),
            color_to_u32(ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.68f)),
            5.0f
        );
    }

    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    for (int i = 0; i < 5; ++i) {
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

    // Right-aligned compact summary on the filter row
    char summary[96];
    std::snprintf(summary, sizeof(summary), "%zu apps  |  %s",
                  filtered_indices_.size(), format_size_kb(shown_size_kb_).c_str());
    float sum_w = ImGui::CalcTextSize(summary).x;
    float sum_x = ImGui::GetWindowWidth() - sum_w - 14.0f;
    float tabs_end = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
    if (sum_x > tabs_end + 16.0f) {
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
    float table_w = ImGui::GetContentRegionAvail().x - (drawer_width > 8.0f ? (drawer_width + 8.0f) : 0.0f);
    if (table_w < 200.0f) table_w = 200.0f;
    float table_h = std::max(120.0f, ImGui::GetContentRegionAvail().y - bottom_reserve);

    ImGui::BeginChild("##AppListCard", ImVec2(table_w, table_h), ImGuiChildFlags_Borders);

    ImGuiTableFlags flags =
        ImGuiTableFlags_RowBg |
        ImGuiTableFlags_Resizable |
        ImGuiTableFlags_Sortable |
        ImGuiTableFlags_ScrollY |
        ImGuiTableFlags_BordersInnerH |
        ImGuiTableFlags_PadOuterX;

    if (ImGui::BeginTable("##AppsTable", 5, flags)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("##Sel",     ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoSort | ImGuiTableColumnFlags_NoResize, 28.0f);
        ImGui::TableSetupColumn("Program",   ImGuiTableColumnFlags_WidthStretch, 0.45f);
        ImGui::TableSetupColumn("Publisher", ImGuiTableColumnFlags_WidthStretch, 0.25f);
        ImGui::TableSetupColumn("Size",      ImGuiTableColumnFlags_WidthFixed,   96.0f);
        ImGui::TableSetupColumn("Installed", ImGuiTableColumnFlags_WidthFixed,   94.0f);
        ImGui::TableHeadersRow();

        if (ImGuiTableSortSpecs* specs = ImGui::TableGetSortSpecs()) {
            if (specs->SpecsDirty && specs->SpecsCount > 0) {
                const auto& sp = specs->Specs[0];
                if (sp.ColumnIndex >= 1 && sp.ColumnIndex <= 4) {
                    sort_col_ = static_cast<SortColumn>(sp.ColumnIndex - 1);
                    sort_asc_ = (sp.SortDirection == ImGuiSortDirection_Ascending);
                    rebuild_filtered_indices();
                }
                specs->SpecsDirty = false;
            }
        }

        const float row_item_h = ImGui::GetFrameHeight();
        const float row_min_h = row_item_h + 4.0f;

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(filtered_indices_.size()));
        while (clipper.Step()) {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                InstalledApp& app = apps_[filtered_indices_[row]];
                bool is_selected = (app.id == selected_id_);

                ImGui::TableNextRow(ImGuiTableRowFlags_None, row_min_h);
                ImGui::PushID(row);

                // Column 0: Compact batch checkbox
                ImGui::TableNextColumn();
                ImGui::Checkbox("##chk", &app.selected_batch);

                // Column 1: App icon + Program name + selectable + hover accent + badge
                ImGui::TableNextColumn();
                ImVec2 cell_pos = ImGui::GetCursorScreenPos();
                float col_w = ImGui::GetColumnWidth();

                float& hover_t = row_hover_anim_[app.id];
                ImGuiSelectableFlags sel_flags =
                    ImGuiSelectableFlags_SpanAllColumns |
                    ImGuiSelectableFlags_AllowOverlap;

                if (ImGui::Selectable("##row", is_selected, sel_flags, ImVec2(0.0f, row_item_h))) {
                    selected_id_ = is_selected ? "" : app.id;
                }

                ImVec2 rmin = ImGui::GetItemRectMin();
                ImVec2 rmax = ImGui::GetItemRectMax();
                bool hovered = ImGui::IsItemHovered();
                hover_t = exp_decay(hover_t, (hovered || is_selected) ? 1.0f : 0.0f, 18.0f, dt);

                ImDrawList* dl = ImGui::GetWindowDrawList();
                if (hover_t > 0.01f) {
                    ImVec4 bar_col = is_selected ? kAccent : ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.55f * hover_t);
                    dl->AddRectFilled(
                        ImVec2(rmin.x + 1.0f, rmin.y + 2.0f),
                        ImVec2(rmin.x + 3.5f, rmax.y - 2.0f),
                        color_to_u32(bar_col),
                        2.0f
                    );
                }

                const float icon_sz = std::max(16.0f, row_item_h - 6.0f);
                const float icon_x = cell_pos.x + 6.0f;
                const float icon_y = cell_pos.y + (row_item_h - icon_sz) * 0.5f;
                ImTextureID app_tex = icons_ ? icons_->get_app_icon(app) : static_cast<ImTextureID>(0);
                if (app_tex != static_cast<ImTextureID>(0)) {
                    dl->AddImage(app_tex, ImVec2(icon_x, icon_y), ImVec2(icon_x + icon_sz, icon_y + icon_sz));
                }

                const float text_x = icon_x + icon_sz + 8.0f;
                ImVec2 name_sz = ImGui::CalcTextSize(app.name.c_str());
                const float text_y = cell_pos.y + (row_item_h - name_sz.y) * 0.5f;

                float badge_reserve = 4.0f;
                const char* badge_text = nullptr;
                ImVec4 badge_col = kAccent;
                ImVec2 badge_sz(0.0f, 0.0f);
                if (app.is_orphan || app.hive == RegHive::StoreAppX) {
                    badge_text = app.is_orphan ? "ORPHAN" : "STORE";
                    badge_col = app.is_orphan ? kDanger : kPurple;
                    badge_sz = calc_badge_size(badge_text);
                    badge_reserve = badge_sz.x + 12.0f;
                }

                const float max_text_x = cell_pos.x + col_w - badge_reserve;
                dl->PushClipRect(ImVec2(text_x, cell_pos.y), ImVec2(std::max(text_x, max_text_x), cell_pos.y + row_item_h), true);
                dl->AddText(ImVec2(text_x, text_y), color_to_u32(kTextPrimary), app.name.c_str());
                dl->PopClipRect();

                if (badge_text) {
                    float badge_x = std::min(text_x + name_sz.x + 8.0f, cell_pos.x + col_w - badge_sz.x - 4.0f);
                    if (badge_x > text_x + 24.0f) {
                        float badge_y = cell_pos.y + (row_item_h - badge_sz.y) * 0.5f;
                        draw_pill_badge_at(dl, ImVec2(badge_x, badge_y), badge_text, badge_col);
                    }
                }

                if (ImGui::BeginPopupContextItem("##RowCtx")) {
                    selected_id_ = app.id;
                    if (ImGui::MenuItem("Uninstall")) {
                        start_uninstall(app, false);
                    }
                    if (!app.quiet_uninstall_string.empty() && ImGui::MenuItem("Quiet Uninstall")) {
                        start_uninstall(app, true);
                    }
                    if (app.hive != RegHive::StoreAppX && ImGui::MenuItem("Force Removal (Deep Scan)")) {
                        start_leftover_scan(app, true);
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem("Open Install Folder", nullptr, false, !app.install_location.empty())) {
                        if (!open_install_folder(app)) {
                            push_toast("Install folder does not exist.", kWarning);
                        }
                    }
                    if (app.hive != RegHive::StoreAppX && ImGui::MenuItem("Jump to Registry Entry")) {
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

                // Column 2: Publisher
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(kTextMuted, "%s", app.publisher.empty() ? "-" : app.publisher.c_str());

                // Column 3: Size with subtle proportional micro-bar
                ImGui::TableNextColumn();
                if (app.estimated_size_kb > 0) {
                    ImVec2 s_pos = ImGui::GetCursorScreenPos();
                    float s_col_w = ImGui::GetColumnWidth();
                    float frac = std::clamp(
                        std::sqrt(static_cast<float>(app.estimated_size_kb) / static_cast<float>(max_shown_size_kb_)),
                        0.04f, 1.0f
                    );
                    ImVec4 bar_tint = (app.estimated_size_kb >= 512000)
                        ? ImVec4(kWarning.x, kWarning.y, kWarning.z, 0.16f)
                        : ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.13f);
                    dl->AddRectFilled(
                        ImVec2(s_pos.x, s_pos.y + row_item_h - 3.0f),
                        ImVec2(s_pos.x + (s_col_w - 4.0f) * frac, s_pos.y + row_item_h - 1.0f),
                        color_to_u32(bar_tint),
                        1.0f
                    );
                }
                ImGui::AlignTextToFramePadding();
                ImVec4 size_col = (app.estimated_size_kb >= 512000) ? kWarning : kTextPrimary;
                ImGui::TextColored(size_col, "%s", format_size_kb(app.estimated_size_kb).c_str());

                // Column 4: Install Date
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(kTextMuted, "%s", format_install_date(app.install_date).c_str());

                ImGui::PopID();
            }
        }

        ImGui::EndTable();
    }

    ImGui::EndChild();
}

void AppUI::draw_details_drawer(float drawer_width, float bottom_reserve) {
    const InstalledApp* sel = nullptr;
    for (const auto& a : apps_) {
        if (a.id == selected_id_) {
            sel = &a;
            break;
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

    // Header row with app icon and close button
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
    }

    if (!sel->publisher.empty()) {
        ImGui::TextColored(kTextMuted, "%s", sel->publisher.c_str());
    }

    ImGui::Spacing();

    // Compact action buttons
    float btn_w = ImGui::GetContentRegionAvail().x;
    ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kAccentHover);
    if (ImGui::Button("Uninstall", ImVec2(btn_w, 30.0f))) {
        start_uninstall(*sel, false);
    }
    ImGui::PopStyleColor(2);

    if (sel->hive != RegHive::StoreAppX) {
        float half_w = (btn_w - 7.0f) * 0.5f;
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(kDanger.x, kDanger.y, kDanger.z, 0.22f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(kDanger.x, kDanger.y, kDanger.z, 0.38f));
        if (ImGui::Button("Force Remove", ImVec2(half_w, 28.0f))) {
            start_leftover_scan(*sel, true);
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

    // Compact 2-column metadata grid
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
    if (!sel->install_location.empty() && ImGui::Button("Open Folder", ImVec2(half_w, 26.0f))) {
        if (!open_install_folder(*sel)) {
            push_toast("Folder not found on disk.", kWarning);
        }
    }
    if (!sel->install_location.empty() && sel->hive != RegHive::StoreAppX) ImGui::SameLine();
    if (sel->hive != RegHive::StoreAppX &&
        ImGui::Button("Regedit", ImVec2(sel->install_location.empty() ? btn_w : half_w, 26.0f))) {
        open_in_regedit(sel->full_reg_path());
    }

    ImGui::EndChild();
    ImGui::PopStyleVar();
}

void AppUI::draw_batch_bar(float batch_bar_height) {
    int selected = count_batch_selected();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kBgElevated);
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.55f));
    ImGui::BeginChild("##BatchBar", ImVec2(0.0f, batch_bar_height), ImGuiChildFlags_Borders);

    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(kTextPrimary, "%d selected for batch uninstall", selected);

    float right_x = ImGui::GetWindowWidth() - 246.0f;
    if (right_x > 220.0f) ImGui::SameLine(right_x);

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

void AppUI::draw_status_bar() {
    ImGui::Spacing();
    ImGui::TextColored(kTextDim, "Ctrl+F Search  |  F5 Refresh  |  Del Uninstall  |  Right-click row for actions");

    char size_status[64]{};
    const char* right_txt = "Ready";
    ImVec4 right_col = kTextDim;
    if (is_refreshing_) {
        right_txt = "Scanning registry...";
        right_col = kAccent;
    } else if (active_uninstall_proc_) {
        right_txt = "Uninstaller active...";
        right_col = kAccent;
    } else if (size_scanner_.is_running()) {
        std::snprintf(size_status, sizeof(size_status), "Sizing folders (%d/%d)...",
                      size_scanner_.completed_count(), size_scanner_.total_count());
        right_txt = size_status;
        right_col = kAccent;
    }
    float rw = ImGui::CalcTextSize(right_txt).x;
    float rx = ImGui::GetWindowWidth() - rw - 14.0f;
    if (rx > 420.0f) {
        ImGui::SameLine(rx);
        ImGui::TextColored(right_col, "%s", right_txt);
    }
}

void AppUI::draw_leftover_modal(float dt) {
    if (leftover_modal_open_) {
        ImGui::OpenPopup("Leftover Scan");
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(700.0f, 440.0f), ImGuiCond_Appearing);

    if (ImGui::BeginPopupModal("Leftover Scan", &leftover_modal_open_, ImGuiWindowFlags_NoCollapse)) {
        ImGui::Text("Target: %s", scan_target_app_.name.c_str());
        ImGui::Spacing();

        if (is_scanning_leftovers_) {
            float target = scan_progress_.fraction.load();
            scan_bar_anim_ = exp_decay(scan_bar_anim_, target, 10.0f, dt);
            ImGui::ProgressBar(scan_bar_anim_, ImVec2(-1.0f, 20.0f));
            ImGui::TextColored(kTextMuted, "Scanning files and registry... (%d hits)", scan_progress_.found_count.load());

            if (ImGui::Button("Cancel Scan")) {
                scan_progress_.cancel.store(true);
            }
        } else {
            uint64_t selected_bytes = 0;
            int selected_count = 0;
            for (const auto& item : leftovers_) {
                if (item.selected) {
                    ++selected_count;
                    selected_bytes += item.size_bytes;
                }
            }

            ImGui::TextColored(kTextMuted, "Found %zu items (%d selected, %s)",
                               leftovers_.size(), selected_count, format_size_bytes(selected_bytes).c_str());

            ImGui::BeginChild("##LeftoverList", ImVec2(0.0f, -66.0f), ImGuiChildFlags_Borders);
            for (size_t i = 0; i < leftovers_.size(); ++i) {
                auto& item = leftovers_[i];
                ImGui::PushID(static_cast<int>(i));
                ImGui::Checkbox("##sel", &item.selected);
                ImGui::SameLine();

                const char* tag = (item.kind == LeftoverKind::RegistryKey) ? "[REG]" :
                                  (item.kind == LeftoverKind::Directory)   ? "[DIR]" : "[FILE]";
                ImVec4 tag_col = (item.kind == LeftoverKind::RegistryKey) ? kWarning : kAccent;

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
                ImGui::TextColored(kSuccess, "Clean. No leftover files or registry entries detected.");
            }
            ImGui::EndChild();

            ImGui::Spacing();
            ImGui::Checkbox("Move files to Recycle Bin (safer)", &use_recycle_bin_);

            if (selected_count > 0) {
                ImGui::PushStyleColor(ImGuiCol_Button, kDanger);
                if (ImGui::Button("Remove Selected")) {
                    CleanReport rep = delete_leftovers(leftovers_, use_recycle_bin_);
                    char buf[160];
                    std::snprintf(buf, sizeof(buf), "Removed %d items (%s), %d failed.",
                                  rep.deleted_count, format_size_bytes(rep.freed_bytes).c_str(), rep.failed_count);
                    push_toast(buf, rep.failed_count == 0 ? kSuccess : kWarning);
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

void AppUI::draw_about_modal() {
    if (about_modal_open_) {
        ImGui::OpenPopup("About SweepBai");
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(450.0f, 325.0f), ImGuiCond_Appearing);

    if (ImGui::BeginPopupModal("About SweepBai", &about_modal_open_, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse)) {
        ImVec2 emb_pos = ImGui::GetCursorScreenPos();
        ImTextureID brand_tex = icons_ ? icons_->brand_icon() : static_cast<ImTextureID>(0);
        if (brand_tex != static_cast<ImTextureID>(0)) {
            ImGui::GetWindowDrawList()->AddImage(brand_tex, emb_pos, ImVec2(emb_pos.x + 44.0f, emb_pos.y + 44.0f));
        } else {
            draw_app_emblem(ImGui::GetWindowDrawList(), emb_pos, 44.0f);
        }
        ImGui::Dummy(ImVec2(44.0f, 44.0f));

        ImGui::SameLine(0.0f, 12.0f);
        ImGui::BeginGroup();
        ImGui::TextColored(kTextPrimary, "SweepBai Uninstaller");
        ImGui::TextColored(kAccent, "Version %s  (Windows x64 Native)", kAppVersion);
        ImGui::TextColored(kTextMuted, "Developed by leebayouk");
        ImGui::EndGroup();

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::TextWrapped(
            "SweepBai is a lightweight, portable Windows uninstaller designed to be fast, "
            "clean, and thorough with zero runtime bloat."
        );

        ImGui::Spacing();
        ImGui::BulletText("Win32, HKLM/HKCU, and Microsoft Store (AppX) removal");
        ImGui::BulletText("Orphaned entry detection & batch uninstall queue");
        ImGui::BulletText("Deep leftover file & registry cleaner with Recycle Bin safety");
        ImGui::BulletText("SHA-256 verified GitHub Releases auto-updater");

        ImGui::Spacing();
        ImGui::TextColored(kTextDim, "Built with C++20, Win32, Direct3D 11, and Dear ImGui.");

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        std::string repo_url = "https://github.com/" + std::string(kGithubRepo);
        std::string rel_url = repo_url + "/releases";

        ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kAccentHover);
        if (ImGui::Button("GitHub Repo", ImVec2(114.0f, 28.0f))) {
            open_url(repo_url);
        }
        ImGui::PopStyleColor(2);

        ImGui::SameLine();
        if (ImGui::Button("Releases", ImVec2(98.0f, 28.0f))) {
            open_url(rel_url);
        }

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
