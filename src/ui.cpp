#include "ui.hpp"
#include "logic.hpp"
#include "registry_scanner.hpp"
#include "version.hpp"
#include "win_utils.hpp"

#include <imgui.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>

namespace ub {

namespace {

// Layered dark slate palette matching v1.3.5 preview (#13171F base, #171C26 sidebar/drawer, #1B212C cards)
constexpr ImVec4 kBgBase       = { 0.075f, 0.090f, 0.122f, 1.0f };
constexpr ImVec4 kBgSidebar    = { 0.090f, 0.110f, 0.149f, 1.0f };
constexpr ImVec4 kBgDrawer     = { 0.090f, 0.110f, 0.149f, 1.0f };
constexpr ImVec4 kBgCard       = { 0.106f, 0.129f, 0.173f, 1.0f };
constexpr ImVec4 kBgCardHov    = { 0.129f, 0.157f, 0.208f, 1.0f };
constexpr ImVec4 kBgHeader     = { 0.090f, 0.110f, 0.149f, 1.0f };
constexpr ImVec4 kBgControl    = { 0.110f, 0.137f, 0.184f, 1.0f };
constexpr ImVec4 kBgControlHov = { 0.145f, 0.180f, 0.243f, 1.0f };
constexpr ImVec4 kBgRowSel     = { 0.106f, 0.149f, 0.224f, 1.0f };
constexpr ImVec4 kDivider      = { 0.145f, 0.180f, 0.235f, 1.0f };
constexpr ImVec4 kBorder       = { 0.180f, 0.224f, 0.294f, 1.0f };
constexpr ImVec4 kBorderOuter  = { 0.227f, 0.278f, 0.361f, 0.90f };
constexpr ImVec4 kBorderSoft   = { 0.157f, 0.196f, 0.255f, 0.85f };
constexpr ImVec4 kTextPrimary  = { 0.929f, 0.949f, 0.976f, 1.0f };
constexpr ImVec4 kTextMuted    = { 0.569f, 0.620f, 0.702f, 1.0f };
constexpr ImVec4 kTextDim      = { 0.396f, 0.447f, 0.529f, 1.0f };
constexpr ImVec4 kTextOnAccent = { 0.043f, 0.071f, 0.125f, 1.0f };
constexpr ImVec4 kDanger       = { 0.898f, 0.325f, 0.353f, 1.0f };
constexpr ImVec4 kSuccess      = { 0.204f, 0.827f, 0.600f, 1.0f };
constexpr ImVec4 kWarning      = { 0.918f, 0.612f, 0.220f, 1.0f };
constexpr ImVec4 kPurple       = { 0.631f, 0.486f, 0.980f, 1.0f };
constexpr ImVec4 kCyan         = { 0.220f, 0.741f, 0.973f, 1.0f };

constexpr ImVec4 kAccentPresets[5] = {
    { 0.302f, 0.639f, 1.000f, 1.0f },
    { 0.204f, 0.827f, 0.600f, 1.0f },
    { 0.631f, 0.486f, 0.980f, 1.0f },
    { 0.957f, 0.651f, 0.180f, 1.0f },
    { 0.941f, 0.329f, 0.463f, 1.0f }
};

constexpr const char* kAccentNames[5] = { "Blue", "Emerald", "Violet", "Amber", "Rose" };

enum class VecIcon {
    Search,
    Gear,
    Refresh,
    Grid,
    Rocket,
    Puzzle,
    Camera,
    Broom,
    History,
    Sliders,
    ListBars,
    Trash,
    ShieldCheck,
    ChevronDown,
    Check
};

void draw_vec_icon(ImDrawList* dl, VecIcon icon, ImVec2 center, float r, ImU32 col) {
    const float lw = 1.4f;
    switch (icon) {
        case VecIcon::Search: {
            ImVec2 c(center.x - r * 0.14f, center.y - r * 0.14f);
            float cr = r * 0.54f;
            dl->AddCircle(c, cr, col, 16, lw);
            dl->AddLine(ImVec2(c.x + cr * 0.72f, c.y + cr * 0.72f),
                        ImVec2(center.x + r * 0.78f, center.y + r * 0.78f), col, lw);
            break;
        }
        case VecIcon::Gear: {
            dl->AddCircle(center, r * 0.58f, col, 14, lw);
            dl->AddCircleFilled(center, r * 0.20f, col);
            for (int i = 0; i < 4; ++i) {
                float a = i * 1.5707963f;
                dl->AddLine(
                    ImVec2(center.x + std::cos(a) * r * 0.58f, center.y + std::sin(a) * r * 0.58f),
                    ImVec2(center.x + std::cos(a) * r * 0.90f, center.y + std::sin(a) * r * 0.90f),
                    col, lw
                );
            }
            break;
        }
        case VecIcon::Refresh: {
            dl->PathClear();
            dl->PathArcTo(center, r * 0.68f, 0.55f, 5.45f, 16);
            dl->PathStroke(col, 0, lw);
            ImVec2 tip(center.x + std::cos(5.45f) * r * 0.68f, center.y + std::sin(5.45f) * r * 0.68f);
            dl->AddLine(tip, ImVec2(tip.x - r * 0.42f, tip.y - r * 0.06f), col, lw);
            dl->AddLine(tip, ImVec2(tip.x + r * 0.06f, tip.y - r * 0.42f), col, lw);
            break;
        }
        case VecIcon::Grid: {
            float g = r * 0.16f;
            float s = r * 0.50f;
            dl->AddRect(ImVec2(center.x - g - s, center.y - g - s), ImVec2(center.x - g, center.y - g), col, 1.5f, 0, lw);
            dl->AddRect(ImVec2(center.x + g, center.y - g - s), ImVec2(center.x + g + s, center.y - g), col, 1.5f, 0, lw);
            dl->AddRect(ImVec2(center.x - g - s, center.y + g), ImVec2(center.x - g, center.y + g + s), col, 1.5f, 0, lw);
            dl->AddRect(ImVec2(center.x + g, center.y + g), ImVec2(center.x + g + s, center.y + g + s), col, 1.5f, 0, lw);
            break;
        }
        case VecIcon::Rocket: {
            // Simple clean upward arrow for Startup
            dl->AddLine(ImVec2(center.x, center.y + r * 0.68f), ImVec2(center.x, center.y - r * 0.62f), col, lw);
            dl->AddLine(ImVec2(center.x - r * 0.46f, center.y - r * 0.16f), ImVec2(center.x, center.y - r * 0.66f), col, lw);
            dl->AddLine(ImVec2(center.x + r * 0.46f, center.y - r * 0.16f), ImVec2(center.x, center.y - r * 0.66f), col, lw);
            break;
        }
        case VecIcon::Puzzle: {
            // Simple clean rounded block for Extensions
            dl->AddRect(ImVec2(center.x - r * 0.62f, center.y - r * 0.62f), ImVec2(center.x + r * 0.62f, center.y + r * 0.62f), col, 2.5f, 0, lw);
            dl->AddCircleFilled(center, r * 0.20f, col);
            break;
        }
        case VecIcon::Camera: {
            // Simple clean viewfinder circle for Snapshots
            dl->AddRect(ImVec2(center.x - r * 0.72f, center.y - r * 0.54f), ImVec2(center.x + r * 0.72f, center.y + r * 0.54f), col, 2.5f, 0, lw);
            dl->AddCircle(center, r * 0.26f, col, 12, lw);
            break;
        }
        case VecIcon::Broom: {
            // Simple minimalist 4-point clean sparkle for Junk & Registry
            ImVec2 pts[4] = {
                ImVec2(center.x, center.y - r * 0.80f),
                ImVec2(center.x + r * 0.68f, center.y),
                ImVec2(center.x, center.y + r * 0.80f),
                ImVec2(center.x - r * 0.68f, center.y)
            };
            dl->AddPolyline(pts, 4, col, ImDrawFlags_Closed, lw);
            break;
        }
        case VecIcon::History: {
            dl->AddCircle(center, r * 0.70f, col, 16, lw);
            dl->AddLine(center, ImVec2(center.x, center.y - r * 0.40f), col, lw);
            dl->AddLine(center, ImVec2(center.x + r * 0.34f, center.y + r * 0.14f), col, lw);
            break;
        }
        case VecIcon::Sliders: {
            dl->AddLine(ImVec2(center.x - r * 0.70f, center.y - r * 0.38f), ImVec2(center.x + r * 0.70f, center.y - r * 0.38f), col, lw);
            dl->AddCircleFilled(ImVec2(center.x - r * 0.24f, center.y - r * 0.38f), r * 0.20f, col);
            dl->AddLine(ImVec2(center.x - r * 0.70f, center.y + r * 0.38f), ImVec2(center.x + r * 0.70f, center.y + r * 0.38f), col, lw);
            dl->AddCircleFilled(ImVec2(center.x + r * 0.26f, center.y + r * 0.38f), r * 0.20f, col);
            break;
        }
        case VecIcon::ListBars: {
            for (int row = -1; row <= 1; ++row) {
                float y = center.y + row * r * 0.52f;
                dl->AddLine(ImVec2(center.x - r * 0.68f, y), ImVec2(center.x + r * 0.68f, y), col, lw);
            }
            break;
        }
        case VecIcon::Trash: {
            // Simple clean bin outline (lid + body)
            dl->AddLine(ImVec2(center.x - r * 0.66f, center.y - r * 0.46f), ImVec2(center.x + r * 0.66f, center.y - r * 0.46f), col, lw);
            dl->AddLine(ImVec2(center.x - r * 0.24f, center.y - r * 0.74f), ImVec2(center.x + r * 0.24f, center.y - r * 0.74f), col, lw);
            dl->AddRect(ImVec2(center.x - r * 0.46f, center.y - r * 0.42f), ImVec2(center.x + r * 0.46f, center.y + r * 0.72f), col, 1.5f, 0, lw);
            break;
        }
        case VecIcon::ShieldCheck: {
            // Simple clean check-circle
            dl->AddCircle(center, r * 0.76f, col, 16, lw);
            dl->AddLine(ImVec2(center.x - r * 0.32f, center.y + r * 0.04f), ImVec2(center.x - r * 0.06f, center.y + r * 0.30f), col, lw);
            dl->AddLine(ImVec2(center.x - r * 0.06f, center.y + r * 0.30f), ImVec2(center.x + r * 0.36f, center.y - r * 0.24f), col, lw);
            break;
        }
        case VecIcon::ChevronDown: {
            dl->AddLine(ImVec2(center.x - r * 0.50f, center.y - r * 0.18f), ImVec2(center.x, center.y + r * 0.32f), col, lw);
            dl->AddLine(ImVec2(center.x + r * 0.50f, center.y - r * 0.18f), ImVec2(center.x, center.y + r * 0.32f), col, lw);
            break;
        }
        case VecIcon::Check: {
            dl->AddLine(ImVec2(center.x - r * 0.56f, center.y + r * 0.04f), ImVec2(center.x - r * 0.10f, center.y + r * 0.50f), col, lw + 0.2f);
            dl->AddLine(ImVec2(center.x - r * 0.10f, center.y + r * 0.50f), ImVec2(center.x + r * 0.66f, center.y - r * 0.48f), col, lw + 0.2f);
            break;
        }
    }
}

void draw_hairline_divider(float pad_y = 4.0f) {
    ImGui::Dummy(ImVec2(0.0f, pad_y));
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x;
    float y = std::floor(p.y) + 0.5f;
    ImGui::GetWindowDrawList()->AddLine(
        ImVec2(std::floor(p.x - 14.0f), y),
        ImVec2(std::ceil(p.x + w + 14.0f), y),
        color_to_u32(kDivider),
        1.0f
    );
    ImGui::Dummy(ImVec2(0.0f, pad_y));
}

void draw_app_emblem(ImDrawList* dl, ImVec2 pos, float size, const ImVec4& accent) {
    ImVec2 c(pos.x + size * 0.48f, pos.y + size * 0.48f);
    float r = size * 0.38f;
    dl->AddCircle(c, r, color_to_u32(accent), 20, std::max(2.0f, size * 0.12f));
    ImVec2 bx(pos.x + size * 0.74f, pos.y + size * 0.74f);
    dl->AddCircleFilled(bx, size * 0.24f, color_to_u32(kDanger));
}


ImVec2 calc_badge_size(const char* text) {
    ImVec2 sz = ImGui::CalcTextSize(text);
    return ImVec2(sz.x + 14.0f, sz.y + 4.0f);
}

void draw_pill_badge_at(ImDrawList* dl, ImVec2 pos, const char* text, const ImVec4& tint) {
    ImVec2 sz = ImGui::CalcTextSize(text);
    ImVec4 bg(tint.x, tint.y, tint.z, 0.13f);
    ImVec4 bd(tint.x, tint.y, tint.z, 0.55f);
    float pad_x = 7.0f;
    float pad_y = 2.0f;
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

    size_t lo = 0;
    size_t hi = text.size();
    while (lo < hi) {
        size_t mid = lo + (hi - lo + 1) / 2;
        while (mid > lo && (static_cast<unsigned char>(text[mid]) & 0xC0) == 0x80) --mid;
        if (mid == lo) break;
        float w = ImGui::CalcTextSize(text.data(), text.data() + mid).x;
        if (w <= avail) lo = mid;
        else hi = mid - 1;
    }

    std::string truncated = text.substr(0, lo) + "...";
    dl->AddText(ImVec2(x, y), col, truncated.c_str());
}

bool smooth_icon_only_button(
    const char* id,
    VecIcon icon,
    float size,
    const char* tooltip,
    bool active_tint,
    const ImVec4& tint,
    float& hover_state,
    float dt
) {
    ImVec2 pos = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton(id, ImVec2(size, size));
    bool hovered = ImGui::IsItemHovered();
    bool held = ImGui::IsItemActive();

    hover_state = exp_decay(hover_state, (hovered || held) ? 1.0f : 0.0f, 18.0f, dt);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (active_tint || hover_state > 0.01f) {
        ImVec4 bg = active_tint
            ? ImVec4(tint.x, tint.y, tint.z, 0.16f + 0.08f * hover_state)
            : ImVec4(1.0f, 1.0f, 1.0f, (held ? 0.12f : 0.07f) * hover_state);
        dl->AddRectFilled(pos, ImVec2(pos.x + size, pos.y + size), color_to_u32(bg), 6.0f);
    }
    ImVec4 c = active_tint ? tint : lerp_color(kTextMuted, kTextPrimary, hover_state);
    draw_vec_icon(dl, icon, ImVec2(pos.x + size * 0.5f, pos.y + size * 0.5f), 6.5f, color_to_u32(c));

    if (hovered && tooltip && tooltip[0] != '\0') {
        ImGui::SetTooltip("%s", tooltip);
    }
    return clicked;
}

} // namespace

AppUI::AppUI() {
    is_admin_ = is_process_elevated();
    cleanup_previous_update_files();
    refresh_history();
    check_updates_async(false);
}

AppUI::~AppUI() {
    flush_dirty_note();
    live_tracer_.stop();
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
    drawer_user_width_ = static_cast<float>(std::clamp(settings_.drawer_w, 310, 520));
    refresh_apps_async();
}

void AppUI::persist_settings() {
    settings_.sort_col = static_cast<int>(sort_col_);
    settings_.sort_asc = sort_asc_;
    settings_.drawer_w = std::clamp(static_cast<int>(std::lround(drawer_user_width_)), 310, 520);
    if (hwnd_) {
        int x = 0, y = 0, w = 0, h = 0;
        if (get_normal_window_rect(hwnd_, x, y, w, h)) {
            settings_.has_window_pos = true;
            settings_.window_x = x;
            settings_.window_y = y;
            settings_.window_w = w;
            settings_.window_h = h;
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

void AppUI::select_app_id(const std::string& id) {
    if (selected_id_ != id) {
        bool was_open = !selected_id_.empty() && drawer_spring_.value > 0.5f;
        selected_id_ = id;
        if (!selected_id_.empty()) {
            last_selected_id_ = selected_id_;
            drawer_content_alpha_ = was_open ? 0.35f : 1.0f;
        }
    }
}

void AppUI::apply_theme(float dpi_scale) {
    dpi_scale_ = dpi_scale;
    ImGuiStyle& s = ImGui::GetStyle();
    s = ImGuiStyle();
    ImGui::StyleColorsDark(&s);

    const bool compact = settings_.compact_density;
    const ImVec4 acc = accent_color();

    s.AntiAliasedLines           = true;
    s.AntiAliasedLinesUseTex     = true;
    s.AntiAliasedFill            = true;
    s.CurveTessellationTol       = 0.75f;
    s.CircleTessellationMaxError = 0.20f;
    s.WindowRounding             = 0.0f;
    s.ChildRounding       = 6.0f;
    s.FrameRounding       = 6.0f;
    s.PopupRounding       = 8.0f;
    s.ScrollbarRounding   = 5.0f;
    s.GrabRounding        = 5.0f;
    s.WindowPadding       = ImVec2(14.0f, 8.0f);
    s.FramePadding        = compact ? ImVec2(10.0f, 5.0f) : ImVec2(11.0f, 6.5f);
    s.ItemSpacing         = compact ? ImVec2(7.0f, 5.0f) : ImVec2(9.0f, 7.0f);
    s.CellPadding         = compact ? ImVec2(10.0f, 4.0f) : ImVec2(12.0f, 6.0f);
    s.ScrollbarSize       = 8.0f;
    s.WindowBorderSize    = 0.0f;
    s.ChildBorderSize     = 1.0f;
    s.FrameBorderSize     = 1.0f;
    s.PopupBorderSize     = 1.0f;
    s.SelectableTextAlign = ImVec2(0.0f, 0.5f);

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]             = kBgBase;
    c[ImGuiCol_ChildBg]              = kBgBase;
    c[ImGuiCol_PopupBg]              = kBgControl;
    c[ImGuiCol_Border]               = kBorder;
    c[ImGuiCol_Text]                 = kTextPrimary;
    c[ImGuiCol_TextDisabled]         = kTextMuted;
    c[ImGuiCol_FrameBg]              = kBgControl;
    c[ImGuiCol_FrameBgHovered]       = kBgControlHov;
    c[ImGuiCol_FrameBgActive]        = ImVec4(0.145f, 0.188f, 0.251f, 1.0f);
    c[ImGuiCol_Button]               = kBgControl;
    c[ImGuiCol_ButtonHovered]        = kBgControlHov;
    c[ImGuiCol_ButtonActive]         = acc;
    c[ImGuiCol_Header]               = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_HeaderHovered]        = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_HeaderActive]         = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TableHeaderBg]        = kBgHeader;
    c[ImGuiCol_TableRowBg]           = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TableRowBgAlt]        = ImVec4(1.0f, 1.0f, 1.0f, 0.008f);
    c[ImGuiCol_TableBorderLight]     = ImVec4(0.145f, 0.180f, 0.235f, 0.60f);
    c[ImGuiCol_TableBorderStrong]    = kDivider;
    c[ImGuiCol_CheckMark]            = acc;
    c[ImGuiCol_Separator]            = kDivider;
    c[ImGuiCol_ScrollbarBg]          = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab]        = ImVec4(0.24f, 0.29f, 0.37f, 0.65f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.34f, 0.40f, 0.50f, 0.85f);
    c[ImGuiCol_ScrollbarGrabActive]  = acc;

    s.ScaleAllSizes(dpi_scale_);
    sidebar_pill_initialized_ = false;
}

void AppUI::refresh_apps_async() {
    if (is_refreshing_) return;
    is_refreshing_ = true;
    auto custom_dirs = settings_.custom_portable_dirs;
    refresh_future_ = std::async(std::launch::async, [custom_dirs]() {
        return scan_installed_apps(custom_dirs);
    });
}

void AppUI::refresh_startup_async() {
    if (is_scanning_startup_) return;
    is_scanning_startup_ = true;
    startup_future_ = std::async(std::launch::async, []() {
        return scan_startup_items();
    });
}

void AppUI::refresh_extensions_async() {
    if (is_scanning_ext_) return;
    is_scanning_ext_ = true;
    ext_future_ = std::async(std::launch::async, []() {
        return scan_browser_extensions();
    });
}

void AppUI::refresh_features_async() {
    if (is_scanning_features_) return;
    is_scanning_features_ = true;
    features_future_ = std::async(std::launch::async, []() {
        return scan_windows_features_and_appx();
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
    junk_future_ = std::async(std::launch::async, [this]() {
        return scan_junk_items(junk_progress_);
    });
}

void AppUI::start_snapshot_capture(bool is_compare) {
    if (is_capturing_snap_) return;
    is_capturing_snap_ = true;
    snap_is_compare_ = is_compare;
    push_toast(is_compare ? "Comparing system against snapshot..." : "Capturing pre-install snapshot...", accent_color());
    snap_future_ = std::async(std::launch::async, []() {
        return capture_system_snapshot();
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

void AppUI::toggle_app_protected(InstalledApp& app) {
    app.is_protected = !app.is_protected;
    if (app.is_protected) {
        app.selected_batch = false;
        settings_.protected_ids.insert(app.id);
        push_toast("Protected: " + app.name, kSuccess);
    } else {
        settings_.protected_ids.erase(app.id);
        push_toast("Unprotected: " + app.name, kWarning);
    }
    persist_settings();
}

void AppUI::flush_dirty_note() {
    if (!note_dirty_ || note_synced_id_.empty()) return;
    note_dirty_ = false;
    if (note_buf_[0] == '\0') settings_.app_notes.erase(note_synced_id_);
    else settings_.app_notes[note_synced_id_] = note_buf_;
    persist_settings();
}

void AppUI::sync_note_buffer(const std::string& app_id) {
    if (note_synced_id_ == app_id) return;
    flush_dirty_note();
    note_synced_id_ = app_id;
    note_buf_[0] = '\0';
    auto it = settings_.app_notes.find(app_id);
    if (it != settings_.app_notes.end()) {
        std::snprintf(note_buf_, sizeof(note_buf_), "%s", it->second.c_str());
    }
}

void AppUI::proceed_pending_action() {
    proc_blocker_open_ = false;
    PendingActionKind kind = pending_action_kind_;
    InstalledApp target = pending_action_app_;
    pending_action_kind_ = PendingActionKind::None;
    blocking_procs_.clear();

    if (kind == PendingActionKind::ForceRemove) {
        start_leftover_scan(target, true);
    } else if (kind == PendingActionKind::WingetUninstall) {
        execute_winget_uninstall(target);
    } else if (kind == PendingActionKind::Uninstall || kind == PendingActionKind::QuietUninstall) {
        execute_uninstall(target, kind == PendingActionKind::QuietUninstall);
    }
}

void AppUI::request_uninstall(const InstalledApp& app, bool quiet) {
    if (app.is_protected) {
        push_toast(app.name + " is Protected. Unlock it first.", kWarning);
        return;
    }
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

void AppUI::request_winget_uninstall(const InstalledApp& app) {
    if (app.is_protected) {
        push_toast(app.name + " is Protected. Unlock it first.", kWarning);
        return;
    }
    auto procs = find_running_processes_in_dir(app.install_location);
    if (!procs.empty()) {
        blocking_procs_ = std::move(procs);
        pending_action_app_ = app;
        pending_action_kind_ = PendingActionKind::WingetUninstall;
        proc_blocker_open_ = true;
        return;
    }
    execute_winget_uninstall(app);
}

void AppUI::request_force_remove(const InstalledApp& app) {
    if (app.is_protected) {
        push_toast(app.name + " is Protected. Unlock it first.", kWarning);
        return;
    }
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
        push_toast("Failed to launch uninstaller. Try WinGet or Force Remove.", kDanger);
        return;
    }

    active_uninstall_app_ = app;
    append_history(quiet ? "Quiet Uninstall" : "Uninstall", app.name, app.estimated_size_kb * 1024ULL);
    refresh_history();

    if (proc) {
        active_uninstall_proc_ = proc;
        push_toast("Uninstalling " + app.name + "...", accent_color());
    } else if (app.hive == RegHive::GameLauncher && app.uninstall_string.empty() && app.quiet_uninstall_string.empty()) {
        push_toast("Opened launcher / Windows Apps for " + app.name + ".", accent_color());
    } else {
        push_toast("Uninstaller launched for " + app.name, accent_color());
    }
}

void AppUI::execute_winget_uninstall(const InstalledApp& app) {
    if (active_uninstall_proc_) {
        push_toast("An uninstaller is already running.", kWarning);
        return;
    }
    HANDLE proc = nullptr;
    if (!launch_winget_uninstall(app, &proc)) {
        push_toast("WinGet uninstall failed to launch.", kDanger);
        return;
    }
    active_uninstall_app_ = app;
    append_history("WinGet Uninstall", app.name, app.estimated_size_kb * 1024ULL);
    refresh_history();
    if (proc) active_uninstall_proc_ = proc;
    push_toast("Running WinGet uninstall for " + app.name + "...", accent_color());
}

void AppUI::start_batch_uninstall() {
    if (active_uninstall_proc_ || batch_running_) {
        push_toast("Another uninstall is already in progress.", kWarning);
        return;
    }
    batch_queue_.clear();
    batch_completed_apps_.clear();
    for (auto& a : apps_) {
        if (a.selected_batch && !a.is_protected) {
            batch_queue_.push_back(a);
            a.selected_batch = false;
        }
    }
    if (batch_queue_.empty()) return;

    batch_running_ = true;
    InstalledApp next = batch_queue_.front();
    batch_queue_.pop_front();
    batch_completed_apps_.push_back(next);
    execute_uninstall(next, settings_.quiet_batch);
}

void AppUI::start_leftover_scan(const InstalledApp& app, bool include_uninstall_key) {
    if (is_scanning_leftovers_) return;
    scan_target_app_ = app;
    leftovers_.clear();
    leftover_filter_buf_[0] = '\0';
    scan_progress_.cancel.store(false);
    scan_progress_.fraction.store(0.0f);
    scan_bar_anim_ = 0.0f;
    is_scanning_leftovers_ = true;
    leftover_modal_open_ = true;

    std::vector<std::string> other_dirs;
    other_dirs.reserve(apps_.size());
    for (const auto& a : apps_) {
        if (a.id != app.id && !a.install_location.empty()) {
            other_dirs.push_back(a.install_location);
        }
    }
    scan_future_ = std::async(std::launch::async, [this, app, include_uninstall_key, other_dirs = std::move(other_dirs)]() {
        return scan_leftovers(app, include_uninstall_key, scan_progress_, other_dirs);
    });
}

void AppUI::start_batch_leftover_scan(const std::vector<InstalledApp>& apps) {
    if (is_scanning_leftovers_ || apps.empty()) return;
    scan_target_app_ = InstalledApp{};
    scan_target_app_.name = "Batch Uninstall (" + std::to_string(apps.size()) + " apps)";
    leftovers_.clear();
    leftover_filter_buf_[0] = '\0';
    scan_progress_.cancel.store(false);
    scan_progress_.fraction.store(0.0f);
    scan_bar_anim_ = 0.0f;
    is_scanning_leftovers_ = true;
    leftover_modal_open_ = true;

    std::unordered_set<std::string> batch_ids;
    for (const auto& a : apps) batch_ids.insert(a.id);
    std::vector<std::string> other_dirs;
    other_dirs.reserve(apps_.size());
    for (const auto& a : apps_) {
        if (!batch_ids.contains(a.id) && !a.install_location.empty()) {
            other_dirs.push_back(a.install_location);
        }
    }
    scan_future_ = std::async(std::launch::async, [this, apps, other_dirs = std::move(other_dirs)]() {
        return scan_leftovers_batch(apps, scan_progress_, other_dirs);
    });
}

void AppUI::start_async_cleanup(std::vector<LeftoverItem> items, std::string action_label, std::string target_label, bool from_modal) {
    if (is_cleaning_items_) return;
    is_cleaning_items_ = true;
    clean_from_modal_ = from_modal;
    clean_is_junk_ = false;
    clean_action_label_ = std::move(action_label);
    clean_target_label_ = std::move(target_label);
    bool use_bin = settings_.use_recycle_bin;
    clean_future_ = std::async(std::launch::async, [items = std::move(items), use_bin]() {
        return delete_leftovers(items, use_bin);
    });
}

void AppUI::start_async_junk_cleanup() {
    if (is_cleaning_items_) return;
    is_cleaning_items_ = true;
    clean_from_modal_ = false;
    clean_is_junk_ = true;
    clean_action_label_ = "Junk Sweep";
    clean_target_label_ = "Junk items";
    auto items_copy = junk_items_;
    bool use_bin = settings_.use_recycle_bin;
    clean_future_ = std::async(std::launch::async, [items_copy = std::move(items_copy), use_bin]() {
        return delete_junk_items(items_copy, use_bin);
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
    if (toasts_.size() > 4) toasts_.erase(toasts_.begin());
}

int AppUI::count_batch_selected() const {
    int n = 0;
    for (const auto& a : apps_) {
        if (a.selected_batch && !a.is_protected) ++n;
    }
    return n;
}

void AppUI::apply_dropped_target(const DropTarget& tgt) {
    if (!tgt.valid) return;
    workspace_ = WorkspaceTab::Apps;

    std::string tgt_dir_low = to_lower_ascii(tgt.install_dir);
    const InstalledApp* matched = nullptr;

    for (const auto& a : apps_) {
        if (!a.install_location.empty()) {
            std::string loc_low = to_lower_ascii(a.install_location);
            if (!tgt_dir_low.empty() && (tgt_dir_low.rfind(loc_low, 0) == 0 || loc_low.rfind(tgt_dir_low, 0) == 0)) {
                matched = &a;
                break;
            }
        }
    }

    if (matched) {
        has_dropped_app_ = false;
        select_app_id(matched->id);
        sync_note_buffer(selected_id_);
        start_signature_check(*matched);
        push_toast("Dropped item matched: " + matched->name, kSuccess);
    } else {
        dropped_app_ = InstalledApp{};
        dropped_app_.id = "TARGET\\" + (tgt.exe_path.empty() ? tgt.install_dir : tgt.exe_path);
        dropped_app_.name = tgt.display_title.empty() ? tgt.exe_name : tgt.display_title;
        dropped_app_.publisher = "Dropped target (" + tgt.exe_name + ")";
        dropped_app_.install_location = tgt.install_dir;
        dropped_app_.display_icon = tgt.exe_path;
        dropped_app_.formatted_date = "-";
        dropped_app_.formatted_size = "-";
        dropped_app_.name_lower = to_lower_ascii(dropped_app_.name);
        dropped_app_.publisher_lower = to_lower_ascii(dropped_app_.publisher);
        dropped_app_.hive = RegHive::Portable;
        has_dropped_app_ = true;
        select_app_id(dropped_app_.id);
        sync_note_buffer(selected_id_);
        start_signature_check(dropped_app_);
        push_toast("Targeted dropped app: " + dropped_app_.name, kWarning);
    }

    if (hwnd_) SetForegroundWindow(hwnd_);
}

void AppUI::handle_dropped_file(const std::wstring& path) {
    DropTarget tgt = resolve_dropped_path(path);
    if (!tgt.valid) {
        push_toast("Dropped item could not be resolved.", kWarning);
        return;
    }
    apply_dropped_target(tgt);
}

void AppUI::handle_shortcuts() {
    ImGuiIO& io = ImGui::GetIO();
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F, false)) {
        focus_search_ = true;
    }
    if (io.KeyCtrl && !leftover_modal_open_ && !about_modal_open_ && !settings_modal_open_ && !proc_blocker_open_ && !reboot_modal_open_) {
        struct ShortcutNav { ImGuiKey key; WorkspaceTab tab; bool system_only; };
        constexpr ShortcutNav kNavKeys[8] = {
            { ImGuiKey_1, WorkspaceTab::Apps,       false },
            { ImGuiKey_2, WorkspaceTab::Apps,       true  },
            { ImGuiKey_3, WorkspaceTab::JunkSweep,  false },
            { ImGuiKey_4, WorkspaceTab::History,    false },
            { ImGuiKey_5, WorkspaceTab::Startup,    false },
            { ImGuiKey_6, WorkspaceTab::Extensions, false },
            { ImGuiKey_7, WorkspaceTab::Snapshots,  false },
            { ImGuiKey_8, WorkspaceTab::Features,   false }
        };
        for (const auto& nav : kNavKeys) {
            if (ImGui::IsKeyPressed(nav.key, false)) {
                workspace_ = nav.tab;
                if (nav.tab == WorkspaceTab::Apps) {
                    AppFilter target_f = nav.system_only ? AppFilter::System : AppFilter::All;
                    if (filter_ != target_f) {
                        filter_ = target_f;
                        rebuild_filtered_indices();
                    }
                } else if (nav.tab == WorkspaceTab::History) {
                    refresh_history();
                }
                break;
            }
        }
    }
    if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) {
        if (workspace_ == WorkspaceTab::Apps && !is_refreshing_) refresh_apps_async();
        else if (workspace_ == WorkspaceTab::Startup && !is_scanning_startup_) refresh_startup_async();
        else if (workspace_ == WorkspaceTab::Extensions && !is_scanning_ext_) refresh_extensions_async();
        else if (workspace_ == WorkspaceTab::Features && !is_scanning_features_) refresh_features_async();
        else if (workspace_ == WorkspaceTab::JunkSweep && !is_scanning_junk_) start_junk_scan();
        else if (workspace_ == WorkspaceTab::History) refresh_history();
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        if (!leftover_modal_open_ && !about_modal_open_ && !settings_modal_open_ && !proc_blocker_open_ && !reboot_modal_open_) {
            if (search_buf_[0] != '\0') {
                search_buf_[0] = '\0';
                rebuild_filtered_indices();
            } else if (!selected_id_.empty()) {
                select_app_id("");
                has_dropped_app_ = false;
            }
        }
    }
    const bool apps_nav_ready = (workspace_ == WorkspaceTab::Apps && !io.WantTextInput &&
        !leftover_modal_open_ && !about_modal_open_ && !settings_modal_open_ && !proc_blocker_open_ && !reboot_modal_open_);

    if (apps_nav_ready && !filtered_indices_.empty()) {
        int cur_pos = -1;
        if (!selected_id_.empty()) {
            for (int i = 0; i < static_cast<int>(filtered_indices_.size()); ++i) {
                if (apps_[filtered_indices_[i]].id == selected_id_) {
                    cur_pos = i;
                    break;
                }
            }
        }

        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true)) {
            int next_pos = (cur_pos < 0) ? 0 : std::min(static_cast<int>(filtered_indices_.size()) - 1, cur_pos + 1);
            const auto& app = apps_[filtered_indices_[next_pos]];
            has_dropped_app_ = false;
            select_app_id(app.id);
            sync_note_buffer(app.id);
            start_signature_check(app);
            scroll_to_selected_ = true;
        } else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true)) {
            int prev_pos = (cur_pos <= 0) ? 0 : (cur_pos - 1);
            const auto& app = apps_[filtered_indices_[prev_pos]];
            has_dropped_app_ = false;
            select_app_id(app.id);
            sync_note_buffer(app.id);
            start_signature_check(app);
            scroll_to_selected_ = true;
        } else if (ImGui::IsKeyPressed(ImGuiKey_Home, false) || ImGui::IsKeyPressed(ImGuiKey_End, false) ||
                   ImGui::IsKeyPressed(ImGuiKey_PageUp, true) || ImGui::IsKeyPressed(ImGuiKey_PageDown, true)) {
            int max_idx = static_cast<int>(filtered_indices_.size()) - 1;
            int target_pos = (cur_pos < 0) ? 0 : cur_pos;
            if (ImGui::IsKeyPressed(ImGuiKey_Home, false)) target_pos = 0;
            else if (ImGui::IsKeyPressed(ImGuiKey_End, false)) target_pos = max_idx;
            else if (ImGui::IsKeyPressed(ImGuiKey_PageUp, true)) target_pos = std::max(0, target_pos - 12);
            else if (ImGui::IsKeyPressed(ImGuiKey_PageDown, true)) target_pos = std::min(max_idx, target_pos + 12);
            const auto& app = apps_[filtered_indices_[target_pos]];
            has_dropped_app_ = false;
            select_app_id(app.id);
            sync_note_buffer(app.id);
            start_signature_check(app);
            scroll_to_selected_ = true;
        } else if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) && cur_pos < 0) {
            const auto& app = apps_[filtered_indices_[0]];
            has_dropped_app_ = false;
            select_app_id(app.id);
            sync_note_buffer(app.id);
            start_signature_check(app);
            scroll_to_selected_ = true;
        } else if (ImGui::IsKeyPressed(ImGuiKey_Space, false) && cur_pos >= 0) {
            auto& app = apps_[filtered_indices_[cur_pos]];
            if (app.is_protected) {
                push_toast(app.name + " is Protected (cannot batch-select).", kWarning);
            } else {
                app.selected_batch = !app.selected_batch;
            }
        } else if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A, false)) {
            bool any_unselected = false;
            for (int idx : filtered_indices_) {
                if (!apps_[idx].is_protected && !apps_[idx].selected_batch) {
                    any_unselected = true;
                    break;
                }
            }
            for (int idx : filtered_indices_) {
                if (!apps_[idx].is_protected) {
                    apps_[idx].selected_batch = any_unselected;
                }
            }
        }
    }

    if (apps_nav_ready && !selected_id_.empty() && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
        for (const auto& a : apps_) {
            if (a.id == selected_id_) {
                request_uninstall(a, false);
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
        sig_cache_.clear();

        std::set<char> drives;
        user_apps_count_ = 0;
        system_apps_count_ = 0;
        for (auto& a : apps_) {
            a.is_protected = settings_.protected_ids.contains(a.id);
            if (a.is_system_component) ++system_apps_count_;
            else ++user_apps_count_;
            if (a.drive_letter != 0) drives.insert(a.drive_letter);
        }
        available_drives_.assign(drives.begin(), drives.end());
        if (drive_filter_ != 0 && !drives.contains(drive_filter_)) {
            drive_filter_ = 0;
        }
        if (!selected_id_.empty() && !(has_dropped_app_ && dropped_app_.id == selected_id_)) {
            bool still_exists = false;
            for (const auto& a : apps_) {
                if (a.id == selected_id_) {
                    still_exists = true;
                    break;
                }
            }
            if (!still_exists) {
                selected_id_.clear();
                last_selected_id_.clear();
            }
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
                    a.formatted_size = format_size_kb(a.estimated_size_kb);
                    a.size_from_disk = true;
                    any_updated = true;
                }
            }
            if (any_updated) {
                if (sort_col_ == SortColumn::Size || filter_ == AppFilter::Large) {
                    rebuild_filtered_indices();
                } else {
                    shown_size_kb_ = 0;
                    for (int idx : filtered_indices_) {
                        shown_size_kb_ += apps_[idx].estimated_size_kb;
                    }
                }
            }
        }
    }

    if (is_deleting_tool_item_ && tool_delete_future_.valid() &&
        tool_delete_future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        bool ok = tool_delete_future_.get();
        is_deleting_tool_item_ = false;
        if (ok) {
            append_history(tool_delete_is_ext_ ? "Remove Extension" : "Delete Startup", tool_delete_history_target_, 0);
            refresh_history();
            push_toast((tool_delete_is_ext_ ? "Removed extension: " : "Removed startup entry: ") + tool_delete_label_, kSuccess);
            if (tool_delete_is_ext_) refresh_extensions_async();
            else refresh_startup_async();
        } else {
            push_toast(tool_delete_is_ext_
                ? "Failed to remove extension (close browser first)."
                : "Could not delete startup entry (try Admin).", kDanger);
        }
    }

    if (is_scanning_startup_ && startup_future_.valid() &&
        startup_future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        startup_items_ = startup_future_.get();
        is_scanning_startup_ = false;
        startup_loaded_ = true;
    }

    if (is_scanning_ext_ && ext_future_.valid() &&
        ext_future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        extensions_ = ext_future_.get();
        is_scanning_ext_ = false;
        ext_loaded_ = true;
    }

    if (is_capturing_snap_ && snap_future_.valid() &&
        snap_future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        SystemSnapshot snap = snap_future_.get();
        is_capturing_snap_ = false;
        if (!snap_is_compare_) {
            baseline_snap_ = std::move(snap);
            snap_diff_items_.clear();
            push_toast("Pre-install snapshot saved (" + baseline_snap_.timestamp + ").", kSuccess);
        } else {
            snap_diff_items_ = diff_system_snapshots(baseline_snap_, snap);
            char msg[96];
            std::snprintf(msg, sizeof(msg), "Snapshot diff found %zu newly added item(s).", snap_diff_items_.size());
            push_toast(msg, snap_diff_items_.empty() ? kSuccess : kWarning);
        }
    }

    if (is_scanning_junk_ && junk_future_.valid() &&
        junk_future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        junk_items_ = junk_future_.get();
        is_scanning_junk_ = false;
        if (junk_items_.empty()) {
            push_toast("System clean! No junk files or broken registry entries found.", kSuccess);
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
                push_toast("UninstallBai v" + std::string(kAppVersion) + " is up to date.", kSuccess);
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
                batch_completed_apps_.push_back(next);
                execute_uninstall(next, settings_.quiet_batch);
            } else {
                bool was_batch = batch_running_;
                batch_running_ = false;
                refresh_apps_async();
                if (was_batch) {
                    push_toast("Batch uninstall finished. Scanning combined leftovers...", kSuccess);
                    start_batch_leftover_scan(batch_completed_apps_);
                    batch_completed_apps_.clear();
                } else {
                    push_toast("Uninstaller finished. Scanning leftovers...", kSuccess);
                    if (active_uninstall_app_.hive != RegHive::StoreAppX) {
                        start_leftover_scan(active_uninstall_app_, false);
                    }
                }
            }
        }
    }


    if (live_tracer_.is_running()) {
        live_tracer_.poll_new_items(snap_diff_items_);
    }

    if (is_scanning_features_ && features_future_.valid() &&
        features_future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        FeaturesScanResult res = features_future_.get();
        win_features_ = std::move(res.features);
        prov_appx_ = std::move(res.provisioned_appx);
        is_scanning_features_ = false;
        features_loaded_ = true;
        if (!res.error.empty()) {
            push_toast(res.error, kWarning);
        }
    }

    if (is_running_feature_op_ && feature_op_future_.valid() &&
        feature_op_future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        auto [ok, msg] = feature_op_future_.get();
        is_running_feature_op_ = false;
        if (ok) {
            push_toast(msg.empty() ? ("Completed: " + feature_op_label_) : msg, kSuccess);
            append_history("Windows Feature", feature_op_label_, 0);
            refresh_history();
            refresh_features_async();
        } else {
            push_toast(msg.empty() ? ("Failed: " + feature_op_label_) : msg, kDanger);
        }
    }

    if (is_cleaning_items_ && clean_future_.valid() &&
        clean_future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        CleanReport rep = clean_future_.get();
        is_cleaning_items_ = false;

        char buf[160];
        if (clean_is_junk_) {
            std::snprintf(buf, sizeof(buf), "Cleaned %d junk & registry items (%d failed).", rep.deleted_count, rep.failed_count);
            push_toast(buf, rep.failed_count == 0 ? kSuccess : kWarning);
            append_history("Junk & Registry", std::to_string(rep.deleted_count) + " items", 0, rep.backup_reg_path);
            refresh_history();
            start_junk_scan();
        } else {
            if (rep.freed_bytes > 0) {
                std::snprintf(buf, sizeof(buf), "Removed %d items (%s), %d failed.",
                              rep.deleted_count, format_size_bytes(rep.freed_bytes).c_str(), rep.failed_count);
            } else {
                std::snprintf(buf, sizeof(buf), "Removed %d items (%d failed).", rep.deleted_count, rep.failed_count);
            }
            push_toast(buf, rep.failed_count == 0 ? kSuccess : kWarning);
            std::string hist_tgt = clean_target_label_.empty() ? (std::to_string(rep.deleted_count) + " items") : clean_target_label_;
            append_history(clean_action_label_, hist_tgt, rep.freed_bytes, rep.backup_reg_path);
            refresh_history();
            if (clean_from_modal_) {
                leftover_modal_open_ = false;
                leftovers_.clear();
            } else {
                snap_diff_items_.clear();
            }
            if (!rep.failed_file_paths.empty()) {
                locked_delete_paths_ = std::move(rep.failed_file_paths);
                reboot_modal_open_ = true;
            }
            refresh_apps_async();
        }
    }

    if (is_killing_procs_ && kill_future_.valid() &&
        kill_future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        int killed = kill_future_.get();
        is_killing_procs_ = false;
        push_toast("Terminated " + std::to_string(killed) + " process(es).", kWarning);
        proceed_pending_action();
    }

    if (is_queuing_reboot_ && reboot_future_.valid() &&
        reboot_future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        int q = reboot_future_.get();
        is_queuing_reboot_ = false;
        if (q > 0) {
            push_toast("Queued " + std::to_string(q) + " locked path(s) to delete on reboot.", kSuccess);
            append_history("Delete on Reboot", std::to_string(q) + " locked items", 0);
            refresh_history();
        } else {
            push_toast("Could not queue reboot delete (run UninstallBai as Admin).", kDanger);
        }
        locked_delete_paths_.clear();
        reboot_modal_open_ = false;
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
    const std::string search_low = (search_buf_[0] != '\0') ? to_lower_ascii(search_buf_) : std::string{};

    for (int i = 0; i < static_cast<int>(apps_.size()); ++i) {
        const auto& a = apps_[i];

        switch (filter_) {
            case AppFilter::All:
                if (a.is_system_component) continue;
                break;
            case AppFilter::Games:
                if (a.hive != RegHive::GameLauncher) continue;
                break;
            case AppFilter::Store:
                if (a.hive != RegHive::StoreAppX) continue;
                break;
            case AppFilter::PkgMgr:
                if (a.hive != RegHive::PackageManager) continue;
                break;
            case AppFilter::Portable:
                if (a.hive != RegHive::Portable) continue;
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

        if (drive_filter_ != 0 && a.drive_letter != drive_filter_) {
            continue;
        }

        if (!search_low.empty()) {
            if (a.name_lower.find(search_low) == std::string::npos &&
                a.publisher_lower.find(search_low) == std::string::npos) {
                continue;
            }
        }
        filtered_indices_.push_back(i);
        shown_size_kb_ += a.estimated_size_kb;
    }

    std::sort(filtered_indices_.begin(), filtered_indices_.end(), [&](int ia, int ib) {
        const auto& a = apps_[ia];
        const auto& b = apps_[ib];
        switch (sort_col_) {
            case SortColumn::Name: {
                int cmp = _stricmp(a.name.c_str(), b.name.c_str());
                return sort_asc_ ? (cmp < 0) : (cmp > 0);
            }
            case SortColumn::Publisher: {
                int cmp = _stricmp(a.publisher.c_str(), b.publisher.c_str());
                if (cmp == 0) cmp = _stricmp(a.name.c_str(), b.name.c_str());
                return sort_asc_ ? (cmp < 0) : (cmp > 0);
            }
            case SortColumn::Size:
                if (a.estimated_size_kb != b.estimated_size_kb) {
                    return compare_optional_size_kb(a.estimated_size_kb, b.estimated_size_kb, sort_asc_);
                }
                return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
            case SortColumn::Date:
                if (a.formatted_date != b.formatted_date) {
                    return compare_optional_date(a.formatted_date, b.formatted_date, sort_asc_);
                }
                return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
        }
        return false;
    });
}

bool AppUI::render(float dt) {
    if (icons_) icons_->begin_frame();
    poll_async_tasks();
    handle_shortcuts();

    bool animating = is_refreshing_ || is_scanning_leftovers_ || is_scanning_startup_ || is_scanning_ext_ ||
                     is_scanning_junk_ || is_checking_updates_ || is_downloading_update_ ||
                     is_capturing_snap_ || is_scanning_features_ || is_running_feature_op_ || is_cleaning_items_ || is_killing_procs_ || is_queuing_reboot_ || is_deleting_tool_item_ ||
                     live_tracer_.is_running() || !sig_checking_id_.empty() ||
                     (active_uninstall_proc_ != nullptr) || !toasts_.empty();
    if (is_refreshing_ || is_downloading_update_ || is_scanning_junk_ || is_capturing_snap_ ||
        is_scanning_features_ || is_running_feature_op_ || is_cleaning_items_) {
        shimmer_time_ += dt;
    }

    if (drawer_content_alpha_ < 0.999f) {
        drawer_content_alpha_ = exp_decay(drawer_content_alpha_, 1.0f, 16.0f, dt);
        animating = true;
    }

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);

    ImGuiWindowFlags root_flags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse;

    ImGui::Begin("##UninstallBaiRoot", nullptr, root_flags);

    draw_top_bar(dt);
    draw_hairline_divider(4.0f);

    bool show_banner = (update_info_.available && !update_banner_dismissed_) || is_downloading_update_;
    if (update_banner_spring_.step(show_banner ? 1.0f : 0.0f, 360.0f, 38.0f, dt)) animating = true;
    if (update_banner_spring_.value > 0.02f) draw_update_banner(dt);

    const float status_bar_h = sc(34.0f);
    const float sidebar_w = std::min(sc(196.0f), vp->Size.x * 0.23f);

    if (draw_sidebar(dt, sidebar_w, status_bar_h)) animating = true;
    ImGui::SameLine(0.0f, sc(12.0f));

    ImGui::BeginGroup();
    if (workspace_ == WorkspaceTab::Apps) {
        float target_drawer = selected_id_.empty() ? 0.0f : 1.0f;
        if (drawer_spring_.step(target_drawer, 360.0f, 38.0f, dt)) animating = true;

        int batch_count = count_batch_selected();
        if (batch_bar_spring_.step(batch_count > 0 ? 1.0f : 0.0f, 360.0f, 38.0f, dt)) animating = true;

        float batch_bar_h = sc(40.0f) * std::clamp(batch_bar_spring_.value, 0.0f, 1.0f);
        float bottom_reserve = status_bar_h + (batch_bar_h > 4.0f ? (batch_bar_h + sc(6.0f)) : 0.0f);
        float max_drawer_w = clamp_drawer_width(sc(drawer_user_width_), ImGui::GetContentRegionAvail().x, dpi_scale_);
        float current_drawer_w = max_drawer_w * std::clamp(drawer_spring_.value, 0.0f, 1.0f);

        draw_app_cards(dt, current_drawer_w, bottom_reserve);
        if (current_drawer_w > 8.0f) {
            ImGui::SameLine(0.0f, 0.0f);
            draw_details_drawer(current_drawer_w, max_drawer_w, bottom_reserve);
        }
        if (batch_bar_h > 4.0f) draw_batch_bar(batch_bar_h);
    } else if (workspace_ == WorkspaceTab::Startup) {
        if (!startup_loaded_ && !is_scanning_startup_) refresh_startup_async();
        draw_startup_view(status_bar_h);
    } else if (workspace_ == WorkspaceTab::Extensions) {
        if (!ext_loaded_ && !is_scanning_ext_) refresh_extensions_async();
        draw_extensions_view(status_bar_h);
    } else if (workspace_ == WorkspaceTab::Snapshots) {
        draw_snapshots_view(status_bar_h);
    } else if (workspace_ == WorkspaceTab::Features) {
        if (!features_loaded_ && !is_scanning_features_) refresh_features_async();
        draw_features_view(status_bar_h);
    } else if (workspace_ == WorkspaceTab::JunkSweep) {
        draw_junk_view(dt, status_bar_h);
    } else if (workspace_ == WorkspaceTab::History) {
        draw_history_view(status_bar_h);
    }
    ImGui::EndGroup();

    draw_status_bar();
    draw_proc_blocker_modal();
    draw_reboot_queue_modal();
    draw_leftover_modal(dt);
    draw_settings_modal();
    draw_about_modal();
    draw_toasts(dt);

    if (!hwnd_ || !IsZoomed(hwnd_)) {
        ImDrawList* fg = ImGui::GetForegroundDrawList();
        float radius = 12.0f * dpi_scale_;
        fg->AddRect(
            ImVec2(vp->Pos.x + 0.5f, vp->Pos.y + 0.5f),
            ImVec2(vp->Pos.x + vp->Size.x - 0.5f, vp->Pos.y + vp->Size.y - 0.5f),
            color_to_u32(kBorderOuter),
            radius,
            0,
            1.0f
        );
    }

    ImGui::End();

    for (int idx : filtered_indices_) {
        float v = apps_[idx].hover_anim;
        if (v > 0.001f && v < 0.999f) {
            animating = true;
            break;
        }
    }
    for (float v : top_btn_hover_) {
        if (v > 0.001f && v < 0.999f) {
            animating = true;
            break;
        }
    }
    for (float v : sidebar_hover_) {
        if (v > 0.001f && v < 0.999f) {
            animating = true;
            break;
        }
    }
    for (int i = 0; i < 3; ++i) {
        if (title_btn_hover_[i] > 0.001f && title_btn_hover_[i] < 0.999f) {
            animating = true;
            break;
        }
    }

    if (splitter_hover_ > 0.001f && splitter_hover_ < 0.999f) animating = true;
    if (logo_hover_ > 0.001f && logo_hover_ < 0.999f) animating = true;
    if (icons_ && icons_->has_pending_loads()) animating = true;
    return animating;
}

void AppUI::draw_top_bar(float dt) {
    const ImVec4 acc = accent_color();
    const float bar_h = std::max(ImGui::GetFrameHeight(), sc(36.0f));
    const float emblem_sz = sc(30.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float row_y = ImGui::GetCursorScreenPos().y;
    const float brand_start_x = ImGui::GetCursorScreenPos().x;

    auto handle_drag_region = [&](const char* id, float w) {
        if (w <= 4.0f) return;
        ImGui::InvisibleButton(id, ImVec2(w, bar_h));
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0) && hwnd_) {
            ShowWindow(hwnd_, IsZoomed(hwnd_) ? SW_RESTORE : SW_MAXIMIZE);
        } else if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 2.0f) && hwnd_) {
            ReleaseCapture();
            SendMessageW(hwnd_, WM_NCLBUTTONDOWN, HTCAPTION, 0);
            ImGui::GetIO().AddMouseButtonEvent(0, false);
        }
    };

    if (font_title_) ImGui::PushFont(font_title_);
    ImVec2 title_sz = ImGui::CalcTextSize("UninstallBai");
    if (font_title_) ImGui::PopFont();

    // Clickable logo icon opens the About modal
    const float logo_btn_w = emblem_sz + sc(6.0f);
    ImVec2 logo_btn_pos(brand_start_x, row_y);
    bool logo_clicked = ImGui::InvisibleButton("##BrandLogoBtn", ImVec2(logo_btn_w, bar_h));
    bool logo_hov = ImGui::IsItemHovered();
    logo_hover_ = exp_decay(logo_hover_, logo_hov ? 1.0f : 0.0f, 18.0f, dt);
    if (logo_hover_ > 0.01f) {
        dl->AddRectFilled(
            logo_btn_pos,
            ImVec2(logo_btn_pos.x + logo_btn_w, logo_btn_pos.y + bar_h),
            color_to_u32(ImVec4(acc.x, acc.y, acc.z, 0.16f * logo_hover_)),
            7.0f
        );
        dl->AddRect(
            logo_btn_pos,
            ImVec2(logo_btn_pos.x + logo_btn_w, logo_btn_pos.y + bar_h),
            color_to_u32(ImVec4(acc.x, acc.y, acc.z, 0.55f * logo_hover_)),
            7.0f
        );
    }
    ImVec2 emb_pos(brand_start_x + sc(3.0f), std::floor(row_y + (bar_h - emblem_sz) * 0.5f));
    ImTextureID brand_tex = icons_ ? icons_->brand_icon() : static_cast<ImTextureID>(0);
    if (brand_tex != static_cast<ImTextureID>(0)) {
        dl->AddImage(brand_tex, emb_pos, ImVec2(emb_pos.x + emblem_sz, emb_pos.y + emblem_sz));
    } else {
        draw_app_emblem(dl, emb_pos, emblem_sz, acc);
    }
    if (logo_hov) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::SetTooltip("About UninstallBai");
    }
    if (logo_clicked) {
        about_modal_open_ = true;
    }

    // Draggable title text next to logo
    ImGui::SameLine(0.0f, sc(6.0f));
    ImVec2 title_pos = ImGui::GetCursorScreenPos();
    handle_drag_region("##BrandTitleDrag", title_sz.x);
    if (font_title_) ImGui::PushFont(font_title_);
    dl->AddText(
        ImVec2(title_pos.x, std::floor(row_y + (bar_h - title_sz.y) * 0.5f)),
        color_to_u32(kTextPrimary), "UninstallBai"
    );
    if (font_title_) ImGui::PopFont();

    // Clickable version pill ("v1.3.7") directly checks for UninstallBai updates
    char ver_badge[32];
    std::snprintf(ver_badge, sizeof(ver_badge), "v%s", kAppVersion);
    ImGui::SameLine(0.0f, sc(8.0f));
    ImVec2 vsz = calc_badge_size(ver_badge);
    ImVec2 vpos = ImGui::GetCursorScreenPos();
    float vy = std::floor(row_y + (bar_h - vsz.y) * 0.5f);
    ImGui::SetCursorScreenPos(ImVec2(vpos.x, vy));
    bool ver_clicked = ImGui::InvisibleButton("##VerUpdatePill", vsz);
    bool ver_hov = ImGui::IsItemHovered();
    top_btn_hover_[1] = exp_decay(top_btn_hover_[1], ver_hov ? 1.0f : 0.0f, 18.0f, dt);
    bool upd_highlight = update_info_.available;
    ImVec4 v_tint = upd_highlight ? acc : lerp_color(kTextMuted, kTextPrimary, top_btn_hover_[1]);
    draw_pill_badge_at(dl, ImVec2(vpos.x, vy), ver_badge, v_tint);
    if (upd_highlight) {
        dl->AddCircleFilled(ImVec2(vpos.x + vsz.x - 2.0f, vy + 2.0f), 3.0f * dpi_scale_, color_to_u32(acc));
    }
    if (ver_hov) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::SetTooltip("%s", is_checking_updates_ ? "Checking for updates..." : "Click to check for UninstallBai updates");
    }
    if (ver_clicked && !is_checking_updates_) {
        check_updates_async(true);
    }

    if (!is_admin_) {
        ImGui::SameLine(0.0f, sc(6.0f));
        float elev_h = std::max(sc(22.0f), bar_h - sc(8.0f));
        float elev_w = std::max(sc(62.0f), ImGui::CalcTextSize("Elevate").x + sc(18.0f));
        ImVec2 ep = ImGui::GetCursorScreenPos();
        ImGui::SetCursorScreenPos(ImVec2(ep.x, std::floor(row_y + (bar_h - elev_h) * 0.5f)));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(kWarning.x, kWarning.y, kWarning.z, 0.14f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(kWarning.x, kWarning.y, kWarning.z, 0.26f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(kWarning.x, kWarning.y, kWarning.z, 0.55f));
        ImGui::PushStyleColor(ImGuiCol_Text, kWarning);
        if (ImGui::Button("Elevate", ImVec2(elev_w, elev_h))) {
            if (relaunch_as_admin()) {
                should_quit_ = true;
                PostQuitMessage(0);
            } else {
                push_toast("Elevation cancelled.", kWarning);
            }
        }
        ImGui::PopStyleColor(4);
    }

    auto filter_display_name = [&]() -> const char* {
        switch (filter_) {
            case AppFilter::All:      return "All Apps";
            case AppFilter::Games:    return "Games";
            case AppFilter::Store:    return "Store Apps";
            case AppFilter::PkgMgr:   return "PkgMgr";
            case AppFilter::Portable: return "Portable";
            case AppFilter::Large:    return "100MB+";
            case AppFilter::Orphans:  return "Orphans";
            case AppFilter::System:   return "System Apps";
        }
        return "All Apps";
    };

    char filter_btn_lbl[48];
    if (drive_filter_ != 0) {
        std::snprintf(filter_btn_lbl, sizeof(filter_btn_lbl), "%s (%c:)", filter_display_name(), drive_filter_);
    } else {
        std::snprintf(filter_btn_lbl, sizeof(filter_btn_lbl), "%s", filter_display_name());
    }

    const bool has_search = (search_buf_[0] != '\0');
    const float filter_btn_w = ImGui::CalcTextSize(filter_btn_lbl).x + sc(34.0f);
    const float util_icons_w = bar_h * 2.0f + sc(4.0f);
    const float cap_btn_w = sc(32.0f);
    const float cap_group_w = sc(14.0f) + cap_btn_w * 3.0f + sc(4.0f);
    const float controls_only_w = sc(10.0f) + filter_btn_w + sc(8.0f) + util_icons_w + cap_group_w;

    const float win_x = ImGui::GetWindowPos().x;
    const float left_end = ImGui::GetItemRectMax().x - win_x;
    const float max_search_w = std::max(sc(170.0f), ImGui::GetWindowWidth() - left_end - controls_only_w - sc(38.0f));
    const float search_w = std::min(sc(340.0f), max_search_w);
    const float right_w = search_w + controls_only_w;
    const float target_x = std::max(left_end + sc(10.0f), ImGui::GetWindowWidth() - right_w - sc(14.0f));

    const float drag_w = target_x - left_end - sc(8.0f);
    if (drag_w > 12.0f) {
        ImGui::SameLine(left_end + sc(4.0f));
        handle_drag_region("##TopBarDrag", drag_w);
    }

    ImGui::SameLine(target_x);

    if (focus_search_) {
        ImGui::SetKeyboardFocusHere();
        focus_search_ = false;
    }

    char search_hint[72];
    switch (workspace_) {
        case WorkspaceTab::Apps:
            std::snprintf(search_hint, sizeof(search_hint), "Search installed apps... (%zu apps total)", filtered_indices_.size());
            break;
        case WorkspaceTab::Startup:    std::snprintf(search_hint, sizeof(search_hint), "Filter startup entries..."); break;
        case WorkspaceTab::Extensions: std::snprintf(search_hint, sizeof(search_hint), "Filter browser extensions..."); break;
        case WorkspaceTab::Snapshots:  std::snprintf(search_hint, sizeof(search_hint), "Filter tracked paths..."); break;
        case WorkspaceTab::Features:   std::snprintf(search_hint, sizeof(search_hint), "Filter features & AppX..."); break;
        case WorkspaceTab::JunkSweep:  std::snprintf(search_hint, sizeof(search_hint), "Filter junk items..."); break;
        case WorkspaceTab::History:    std::snprintf(search_hint, sizeof(search_hint), "Filter history..."); break;
    }

    const float search_pad_y = std::max(sc(5.0f), std::floor((bar_h - ImGui::GetTextLineHeight()) * 0.5f));
    ImGui::SetCursorScreenPos(ImVec2(win_x + target_x, row_y));
    ImVec2 s_pos = ImGui::GetCursorScreenPos();
    const float clear_btn_sz = sc(18.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(sc(28.0f), search_pad_y));
    ImGui::SetNextItemWidth(search_w);
    if (ImGui::InputTextWithHint("##Search", search_hint, search_buf_, sizeof(search_buf_))) {
        rebuild_filtered_indices();
    }
    bool search_active = ImGui::IsItemActive();
    ImVec2 s_max = ImGui::GetItemRectMax();
    ImGui::PopStyleVar();

    if (search_active) {
        dl->AddRect(s_pos, s_max, color_to_u32(ImVec4(acc.x, acc.y, acc.z, 0.85f)), 6.0f, 0, 1.0f);
    }
    draw_vec_icon(
        dl,
        VecIcon::Search,
        ImVec2(s_pos.x + sc(14.0f), (s_pos.y + s_max.y) * 0.5f),
        5.5f * dpi_scale_,
        color_to_u32(search_active ? acc : kTextMuted)
    );

    if (has_search) {
        ImVec2 cb_pos(s_max.x - clear_btn_sz - sc(6.0f), std::floor((s_pos.y + s_max.y - clear_btn_sz) * 0.5f));
        ImGui::SetCursorScreenPos(cb_pos);
        if (ImGui::InvisibleButton("##ClearSearchInline", ImVec2(clear_btn_sz, clear_btn_sz))) {
            search_buf_[0] = '\0';
            rebuild_filtered_indices();
        }
        bool cb_hov = ImGui::IsItemHovered();
        if (cb_hov) {
            dl->AddCircleFilled(ImVec2(cb_pos.x + clear_btn_sz * 0.5f, cb_pos.y + clear_btn_sz * 0.5f),
                                clear_btn_sz * 0.45f, color_to_u32(ImVec4(1.0f, 1.0f, 1.0f, 0.12f)));
            ImGui::SetTooltip("Clear search (Esc)");
        }
        float cx = cb_pos.x + clear_btn_sz * 0.5f;
        float cy = cb_pos.y + clear_btn_sz * 0.5f;
        float xr = 3.5f * dpi_scale_;
        ImU32 xcol = color_to_u32(cb_hov ? kTextPrimary : kTextMuted);
        dl->AddLine(ImVec2(cx - xr, cy - xr), ImVec2(cx + xr, cy + xr), xcol, 1.3f);
        dl->AddLine(ImVec2(cx + xr, cy - xr), ImVec2(cx - xr, cy + xr), xcol, 1.3f);
    }

    // Filter & Sort dropdown ("All Apps v") anchored explicitly to row_y so search clear never shifts controls
    ImGui::SetCursorScreenPos(ImVec2(win_x + target_x + search_w + sc(10.0f), row_y));
    ImVec2 fb_pos = ImGui::GetCursorScreenPos();
    bool fb_clicked = ImGui::InvisibleButton("##FilterDropdownBtn", ImVec2(filter_btn_w, bar_h));
    bool fb_hov = ImGui::IsItemHovered();
    top_btn_hover_[0] = exp_decay(top_btn_hover_[0], fb_hov ? 1.0f : 0.0f, 18.0f, dt);
    ImVec4 fb_bg = lerp_color(kBgControl, kBgControlHov, top_btn_hover_[0]);
    dl->AddRectFilled(fb_pos, ImVec2(fb_pos.x + filter_btn_w, fb_pos.y + bar_h), color_to_u32(fb_bg), 6.0f);
    dl->AddRect(fb_pos, ImVec2(fb_pos.x + filter_btn_w, fb_pos.y + bar_h), color_to_u32(kBorderSoft), 6.0f);
    ImVec2 fl_sz = ImGui::CalcTextSize(filter_btn_lbl);
    dl->AddText(ImVec2(fb_pos.x + sc(11.0f), std::floor(fb_pos.y + (bar_h - fl_sz.y) * 0.5f)), color_to_u32(kTextPrimary), filter_btn_lbl);
    draw_vec_icon(dl, VecIcon::ChevronDown, ImVec2(fb_pos.x + filter_btn_w - sc(13.0f), fb_pos.y + bar_h * 0.5f), 4.8f * dpi_scale_, color_to_u32(kTextMuted));
    if (fb_hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (fb_clicked) ImGui::OpenPopup("##AppFilterSortPopup");

    if (ImGui::BeginPopup("##AppFilterSortPopup")) {
        ImGui::TextColored(kTextMuted, "Filter Category");
        struct FOpt { const char* lbl; AppFilter val; };
        const FOpt fopts[] = {
            { "All Apps",    AppFilter::All },
            { "Games",       AppFilter::Games },
            { "Store Apps",  AppFilter::Store },
            { "PkgMgr",      AppFilter::PkgMgr },
            { "Portable",    AppFilter::Portable },
            { "100MB+",      AppFilter::Large },
            { "Orphans",     AppFilter::Orphans },
            { "System Apps", AppFilter::System }
        };
        for (const auto& opt : fopts) {
            if (ImGui::MenuItem(opt.lbl, nullptr, filter_ == opt.val)) {
                workspace_ = WorkspaceTab::Apps;
                filter_ = opt.val;
                rebuild_filtered_indices();
            }
        }
        if (!available_drives_.empty()) {
            ImGui::Separator();
            ImGui::TextColored(kTextMuted, "Drive");
            if (ImGui::MenuItem("All Drives", nullptr, drive_filter_ == 0)) {
                drive_filter_ = 0;
                rebuild_filtered_indices();
            }
            for (char d : available_drives_) {
                char dlbl[16];
                std::snprintf(dlbl, sizeof(dlbl), "Drive %c:", d);
                if (ImGui::MenuItem(dlbl, nullptr, drive_filter_ == d)) {
                    drive_filter_ = d;
                    rebuild_filtered_indices();
                }
            }
        }
        ImGui::Separator();
        ImGui::TextColored(kTextMuted, "Sort By");
        struct SOpt { const char* lbl; SortColumn col; };
        const SOpt sopts[] = {
            { "Name",           SortColumn::Name },
            { "Size",           SortColumn::Size },
            { "Installed Date", SortColumn::Date },
            { "Publisher",      SortColumn::Publisher }
        };
        for (const auto& so : sopts) {
            if (ImGui::MenuItem(so.lbl, (sort_col_ == so.col) ? (sort_asc_ ? "Asc" : "Desc") : nullptr, sort_col_ == so.col)) {
                if (sort_col_ == so.col) sort_asc_ = !sort_asc_;
                else {
                    sort_col_ = so.col;
                    sort_asc_ = (so.col == SortColumn::Name || so.col == SortColumn::Publisher);
                }
                rebuild_filtered_indices();
                persist_settings();
            }
        }
        ImGui::EndPopup();
    }

    // Ultra-clean 2-icon utility cluster matching preview: Refresh & Settings
    ImGui::SameLine(0.0f, sc(8.0f));
    if (smooth_icon_only_button("##TopRefresh", VecIcon::Refresh, bar_h, "Refresh (F5)", is_refreshing_, acc, top_btn_hover_[2], dt)) {
        if (workspace_ == WorkspaceTab::Startup) refresh_startup_async();
        else if (workspace_ == WorkspaceTab::Extensions) refresh_extensions_async();
        else if (workspace_ == WorkspaceTab::Features) refresh_features_async();
        else if (workspace_ == WorkspaceTab::History) refresh_history();
        else refresh_apps_async();
    }

    ImGui::SameLine(0.0f, sc(4.0f));
    if (smooth_icon_only_button("##TopSettings", VecIcon::Gear, bar_h, "Settings", false, acc, top_btn_hover_[3], dt)) {
        settings_modal_open_ = true;
    }

    // Subtle pixel-snapped vertical separator before integrated window controls
    ImGui::SameLine(0.0f, sc(7.0f));
    ImVec2 sep = ImGui::GetCursorScreenPos();
    float sep_x = std::floor(sep.x) + 0.5f;
    dl->AddLine(ImVec2(sep_x, row_y + 6.0f), ImVec2(sep_x, row_y + bar_h - 6.0f), color_to_u32(kDivider), 1.0f);
    ImGui::Dummy(ImVec2(1.0f, bar_h));

    const char* cap_ids[3]  = { "##CapMin", "##CapMax", "##CapClose" };
    const char* cap_tips[3] = { "Minimize", "Maximize / Restore", "Close" };
    for (int i = 0; i < 3; ++i) {
        ImGui::SameLine(0.0f, i == 0 ? sc(6.0f) : sc(2.0f));
        ImVec2 bp = ImGui::GetCursorScreenPos();
        bool clicked = ImGui::InvisibleButton(cap_ids[i], ImVec2(cap_btn_w, bar_h));
        bool hov = ImGui::IsItemHovered();
        title_btn_hover_[i] = exp_decay(title_btn_hover_[i], hov ? 1.0f : 0.0f, 20.0f, dt);

        if (title_btn_hover_[i] > 0.01f) {
            ImVec4 bg = (i == 2)
                ? ImVec4(0.88f, 0.22f, 0.27f, 0.90f * title_btn_hover_[i])
                : ImVec4(1.0f, 1.0f, 1.0f, 0.08f * title_btn_hover_[i]);
            dl->AddRectFilled(bp, ImVec2(bp.x + cap_btn_w, bp.y + bar_h), color_to_u32(bg), 6.0f);
        }

        ImVec4 icon_col = (i == 2)
            ? lerp_color(kTextMuted, ImVec4(1.0f, 1.0f, 1.0f, 1.0f), title_btn_hover_[i])
            : lerp_color(kTextMuted, kTextPrimary, title_btn_hover_[i]);
        ImU32 ucol = color_to_u32(icon_col);

        float cx = std::floor(bp.x + cap_btn_w * 0.5f) + 0.5f;
        float cy = std::floor(bp.y + bar_h * 0.5f) + 0.5f;
        if (i == 0) {
            dl->AddLine(ImVec2(cx - 5.0f, cy), ImVec2(cx + 5.0f, cy), ucol, 1.4f);
        } else if (i == 1) {
            bool zoomed = (hwnd_ && IsZoomed(hwnd_));
            if (zoomed) {
                dl->AddRect(ImVec2(cx - 3.0f, cy - 5.0f), ImVec2(cx + 5.0f, cy + 3.0f), ucol, 1.0f, 0, 1.25f);
                dl->AddRectFilled(ImVec2(cx - 5.0f, cy - 3.0f), ImVec2(cx + 3.0f, cy + 5.0f), color_to_u32(kBgBase));
                dl->AddRect(ImVec2(cx - 5.0f, cy - 3.0f), ImVec2(cx + 3.0f, cy + 5.0f), ucol, 1.0f, 0, 1.25f);
            } else {
                dl->AddRect(ImVec2(cx - 4.5f, cy - 4.5f), ImVec2(cx + 4.5f, cy + 4.5f), ucol, 1.0f, 0, 1.3f);
            }
        } else {
            dl->AddLine(ImVec2(cx - 4.5f, cy - 4.5f), ImVec2(cx + 4.5f, cy + 4.5f), ucol, 1.45f);
            dl->AddLine(ImVec2(cx + 4.5f, cy - 4.5f), ImVec2(cx - 4.5f, cy + 4.5f), ucol, 1.45f);
        }

        if (hov) ImGui::SetTooltip("%s", cap_tips[i]);
        if (clicked && hwnd_) {
            if (i == 0) ShowWindow(hwnd_, SW_MINIMIZE);
            else if (i == 1) ShowWindow(hwnd_, IsZoomed(hwnd_) ? SW_RESTORE : SW_MAXIMIZE);
            else {
                should_quit_ = true;
                PostQuitMessage(0);
            }
        }
    }

    if (is_refreshing_ || is_capturing_snap_ || is_scanning_features_ || is_running_feature_op_ || is_cleaning_items_) {
        ImVec2 pos = ImGui::GetCursorScreenPos();
        float w = ImGui::GetContentRegionAvail().x;
        float seg_w = w * 0.28f;
        float t = std::fmod(shimmer_time_ * 1.4f, 1.0f);
        float x0 = pos.x + (w + seg_w) * t - seg_w;
        float x1 = std::min(pos.x + w, x0 + seg_w);
        x0 = std::max(pos.x, x0);
        if (x1 > x0) dl->AddRectFilled(ImVec2(x0, pos.y + 1.0f), ImVec2(x1, pos.y + 3.0f), color_to_u32(acc), 2.0f);
    }
}

bool AppUI::draw_sidebar(float dt, float sidebar_width, float bottom_reserve) {
    const ImVec4 acc = accent_color();
    float h = std::max(140.0f, ImGui::GetContentRegionAvail().y - bottom_reserve);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(sc(8.0f), sc(8.0f)));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kBgSidebar);
    ImGui::BeginChild("##LeftSidebar", ImVec2(sidebar_width, h), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 win_pos = ImGui::GetWindowPos();
    ImVec2 win_sz = ImGui::GetWindowSize();

    // Right 1px hairline border separating sidebar from content
    float rx = std::floor(win_pos.x + win_sz.x - 1.0f) + 0.5f;
    dl->AddLine(ImVec2(rx, win_pos.y), ImVec2(rx, win_pos.y + win_sz.y), color_to_u32(kDivider), 1.0f);

    char inst_lbl[40], sys_lbl[40], start_lbl[40], ext_lbl[40], hist_lbl[40];
    std::snprintf(inst_lbl, sizeof(inst_lbl), "Installed Apps (%d)", user_apps_count_);
    std::snprintf(sys_lbl, sizeof(sys_lbl), "System Apps (%d)", system_apps_count_);
    if (startup_loaded_) std::snprintf(start_lbl, sizeof(start_lbl), "Startup (%zu)", startup_items_.size());
    else std::snprintf(start_lbl, sizeof(start_lbl), "Startup");
    if (ext_loaded_) std::snprintf(ext_lbl, sizeof(ext_lbl), "Extensions (%zu)", extensions_.size());
    else std::snprintf(ext_lbl, sizeof(ext_lbl), "Extensions");
    if (!history_.empty()) std::snprintf(hist_lbl, sizeof(hist_lbl), "History / Logs (%zu)", history_.size());
    else std::snprintf(hist_lbl, sizeof(hist_lbl), "History / Logs");

    struct NavItem {
        const char* id;
        VecIcon icon;
        const char* label;
        WorkspaceTab tab;
        bool is_system_shortcut;
        bool show_live_dot;
    };

    const NavItem items[8] = {
        { "##NavInstalled", VecIcon::ListBars, inst_lbl,        WorkspaceTab::Apps,       false, false },
        { "##NavSystem",    VecIcon::Grid,     sys_lbl,         WorkspaceTab::Apps,       true,  false },
        { "##NavJunk",      VecIcon::Broom,    "Junk & Registry",  WorkspaceTab::JunkSweep,  false, false },
        { "##NavHistory",   VecIcon::History,  hist_lbl,        WorkspaceTab::History,    false, false },
        { "##NavStartup",   VecIcon::Rocket,   start_lbl,       WorkspaceTab::Startup,    false, false },
        { "##NavExt",       VecIcon::Puzzle,   ext_lbl,         WorkspaceTab::Extensions, false, false },
        { "##NavSnaps",     VecIcon::Camera,   "Snapshots",     WorkspaceTab::Snapshots,  false, true  },
        { "##NavFeatures",  VecIcon::Sliders,  "Win Features",  WorkspaceTab::Features,   false, false }
    };

    const float item_h = sc(31.0f);
    const float item_w = std::max(80.0f, ImGui::GetContentRegionAvail().x);

    // Draw smooth spring-gliding active pill & 3px left accent bar
    if (sidebar_pill_initialized_) {
        float px = win_pos.x + sc(8.0f);
        dl->AddRectFilled(
            ImVec2(px, sidebar_pill_y_.value),
            ImVec2(px + item_w, sidebar_pill_y_.value + sidebar_pill_h_.value),
            color_to_u32(ImVec4(1.0f, 1.0f, 1.0f, 0.065f)),
            7.0f
        );
        dl->AddRectFilled(
            ImVec2(px + 2.0f, sidebar_pill_y_.value + sc(7.0f)),
            ImVec2(px + 5.0f, sidebar_pill_y_.value + sidebar_pill_h_.value - sc(7.0f)),
            color_to_u32(acc),
            2.0f
        );
    }

    float active_y = 0.0f;
    bool found_active = false;

    for (int i = 0; i < 8; ++i) {
        if (i == 4) {
            ImGui::Dummy(ImVec2(0.0f, sc(4.0f)));
            ImVec2 sp = ImGui::GetCursorScreenPos();
            float sy = std::floor(sp.y) + 0.5f;
            dl->AddLine(ImVec2(sp.x + sc(6.0f), sy), ImVec2(sp.x + item_w - sc(6.0f), sy), color_to_u32(kDivider), 1.0f);
            ImGui::Dummy(ImVec2(0.0f, sc(4.0f)));
        }

        bool active = false;
        if (items[i].tab == WorkspaceTab::Apps) {
            active = (workspace_ == WorkspaceTab::Apps) &&
                     (items[i].is_system_shortcut ? (filter_ == AppFilter::System) : (filter_ != AppFilter::System));
        } else {
            active = (workspace_ == items[i].tab);
        }

        ImVec2 pos = ImGui::GetCursorScreenPos();
        bool clicked = ImGui::InvisibleButton(items[i].id, ImVec2(item_w, item_h));
        bool hov = ImGui::IsItemHovered();
        sidebar_hover_[i] = exp_decay(sidebar_hover_[i], hov ? 1.0f : 0.0f, 18.0f, dt);

        if (!active && sidebar_hover_[i] > 0.01f) {
            dl->AddRectFilled(
                pos,
                ImVec2(pos.x + item_w, pos.y + item_h),
                color_to_u32(ImVec4(1.0f, 1.0f, 1.0f, 0.045f * sidebar_hover_[i])),
                7.0f
            );
        }

        ImVec4 fg_col = active ? kTextPrimary : lerp_color(kTextMuted, kTextPrimary, sidebar_hover_[i]);
        ImVec4 ic_col = active ? acc : lerp_color(kTextMuted, kTextPrimary, sidebar_hover_[i]);
        draw_vec_icon(dl, items[i].icon, ImVec2(pos.x + sc(20.0f), pos.y + item_h * 0.5f), 5.6f * dpi_scale_, color_to_u32(ic_col));

        float ty = std::floor(pos.y + (item_h - ImGui::GetTextLineHeight()) * 0.5f);
        draw_clipped_text(dl, pos.x + sc(34.0f), ty, item_w - sc(44.0f), color_to_u32(fg_col), items[i].label);

        if (items[i].show_live_dot && live_tracer_.is_running()) {
            float pulse = 0.55f + 0.45f * std::sin(static_cast<float>(ImGui::GetTime()) * 6.0f);
            dl->AddCircleFilled(ImVec2(pos.x + item_w - sc(12.0f), pos.y + item_h * 0.5f), 3.5f * dpi_scale_,
                                color_to_u32(ImVec4(kDanger.x, kDanger.y, kDanger.z, pulse)));
        }

        if (active) {
            active_y = pos.y;
            found_active = true;
        }

        if (clicked) {
            workspace_ = items[i].tab;
            if (items[i].tab == WorkspaceTab::Apps) {
                AppFilter target_f = items[i].is_system_shortcut ? AppFilter::System : AppFilter::All;
                if (filter_ != target_f) {
                    filter_ = target_f;
                    rebuild_filtered_indices();
                }
            } else if (items[i].tab == WorkspaceTab::History) {
                refresh_history();
            }
        }
    }

    bool moving = false;
    if (found_active) {
        if (!sidebar_pill_initialized_) {
            sidebar_pill_y_.value = active_y;
            sidebar_pill_h_.value = item_h;
            sidebar_pill_initialized_ = true;
        } else {
            moving |= sidebar_pill_y_.step(active_y, 420.0f, 38.0f, dt);
            moving |= sidebar_pill_h_.step(item_h, 420.0f, 38.0f, dt);
        }
    }

    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    return moving;
}

void AppUI::draw_update_banner(float dt) {
    const ImVec4 acc = accent_color();
    float h = sc(38.0f) * std::clamp(update_banner_spring_.value, 0.0f, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(acc.x, acc.y, acc.z, 0.14f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(acc.x, acc.y, acc.z, 0.50f));
    ImGui::BeginChild("##UpdateBanner", ImVec2(0.0f, h), ImGuiChildFlags_Borders);

    if (is_downloading_update_) {
        float target = update_dl_progress_.fraction.load();
        update_bar_anim_ = exp_decay(update_bar_anim_, target, 12.0f, dt);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(kTextPrimary, "Downloading %s...", update_info_.latest_version.c_str());
        ImGui::SameLine();
        ImGui::ProgressBar(update_bar_anim_, ImVec2(-sc(92.0f), sc(18.0f)));
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(sc(76.0f), 0.0f))) update_dl_progress_.cancel.store(true);
    } else {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(kTextPrimary, "UninstallBai %s is available (SHA-256 verified).", update_info_.latest_version.c_str());
        if (!update_info_.release_notes.empty() && ImGui::IsItemHovered()) {
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(sc(420.0f));
            ImGui::TextUnformatted(update_info_.release_notes.c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
        float right_x = ImGui::GetWindowWidth() - sc(182.0f);
        if (right_x > sc(280.0f)) ImGui::SameLine(right_x);
        ImGui::PushStyleColor(ImGuiCol_Button, acc);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, accent_hover_color());
        ImGui::PushStyleColor(ImGuiCol_Text, kTextOnAccent);
        if (ImGui::Button("Update Now", ImVec2(sc(98.0f), 0.0f))) start_update_download();
        ImGui::PopStyleColor(3);
        ImGui::SameLine();
        if (ImGui::Button("Later", ImVec2(sc(60.0f), 0.0f))) update_banner_dismissed_ = true;
    }

    ImGui::EndChild();
    ImGui::PopStyleColor(2);
}

void AppUI::draw_app_cards(float dt, float drawer_width, float bottom_reserve) {
    const ImVec4 acc = accent_color();
    float list_w = ImGui::GetContentRegionAvail().x - (drawer_width > 8.0f ? drawer_width : 0.0f);
    if (list_w < sc(260.0f)) list_w = sc(260.0f);
    float list_h = std::max(sc(140.0f), ImGui::GetContentRegionAvail().y - bottom_reserve);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(sc(4.0f), sc(6.0f)));
    ImGui::BeginChild("##AppCardsPane", ImVec2(list_w, list_h), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();

    if (filtered_indices_.empty() && !is_refreshing_) {
        ImVec2 avail = ImGui::GetContentRegionAvail();
        ImGui::SetCursorPos(ImVec2(std::max(20.0f, avail.x * 0.5f - sc(120.0f)), std::max(40.0f, avail.y * 0.42f)));
        ImGui::BeginGroup();
        ImGui::TextColored(kTextMuted, "No applications match the current filter.");
        ImGui::Spacing();
        if (ImGui::Button("Reset Filters", ImVec2(sc(120.0f), sc(28.0f)))) {
            search_buf_[0] = '\0';
            filter_ = AppFilter::All;
            drive_filter_ = 0;
            rebuild_filtered_indices();
        }
        ImGui::EndGroup();
        ImGui::EndChild();
        return;
    }

    const float card_h = settings_.compact_density ? sc(50.0f) : sc(58.0f);
    const float card_gap = settings_.compact_density ? sc(5.0f) : sc(7.0f);
    const float step_h = card_h + card_gap;

    if (scroll_to_selected_ && !selected_id_.empty()) {
        for (int i = 0; i < static_cast<int>(filtered_indices_.size()); ++i) {
            if (apps_[filtered_indices_[i]].id == selected_id_) {
                float target_y = static_cast<float>(i) * step_h;
                float cur_y = ImGui::GetScrollY();
                float vis_h = ImGui::GetWindowHeight() - sc(16.0f);
                if (target_y < cur_y) ImGui::SetScrollY(target_y);
                else if (target_y + card_h > cur_y + vis_h) ImGui::SetScrollY(std::max(0.0f, target_y + card_h - vis_h));
                break;
            }
        }
        scroll_to_selected_ = false;
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float card_w = std::max(sc(220.0f), ImGui::GetContentRegionAvail().x - sc(4.0f));
    const float font_h = ImGui::GetTextLineHeight();
    const float btn_h = sc(27.0f);
    const float uninst_w = std::max(sc(96.0f), ImGui::CalcTextSize("Uninstall").x + sc(36.0f));
    const float force_w = std::max(sc(78.0f), ImGui::CalcTextSize("Force").x + sc(34.0f));
    const float btn_gap = sc(6.0f);
    const bool show_inline_btns = (card_w >= sc(440.0f));

    // Lock ItemSpacing.y == card_gap so ImGuiListClipper stride matches step_h to the exact pixel
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, card_gap));

    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(filtered_indices_.size()), step_h);
    while (clipper.Step()) {
        for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
            InstalledApp& app = apps_[filtered_indices_[row]];
            bool is_selected = (app.id == selected_id_);
            bool is_batch = app.selected_batch && !app.is_protected;

            ImGui::PushID(row);
            ImGui::BeginGroup();
            ImVec2 cmin = ImGui::GetCursorScreenPos();
            ImVec2 cmax(cmin.x + card_w, cmin.y + card_h);

            // Compute button coordinates first so card hit area NEVER overlaps the inline buttons
            float right_edge = cmax.x - sc(10.0f);
            float fx = right_edge - force_w;
            float ux = fx - btn_gap - uninst_w;
            float btn_y = std::floor(cmin.y + (card_h - btn_h) * 0.5f);
            float hit_w = show_inline_btns ? std::max(sc(120.0f), (ux - cmin.x) - sc(6.0f)) : card_w;

            // Submit card hit area strictly to the left of the inline buttons (zero input stealing!)
            bool card_clicked = ImGui::InvisibleButton("##CardHit", ImVec2(hit_w, card_h));
            bool card_hov = ImGui::IsItemHovered();

            // Context menu bound to ##CardHit
            if (ImGui::BeginPopupContextItem("##RowCtx")) {
                has_dropped_app_ = false;
                select_app_id(app.id);
                sync_note_buffer(app.id);
                start_signature_check(app);
                if (ImGui::MenuItem("Uninstall", nullptr, false, !app.is_protected && app.hive != RegHive::Portable)) {
                    request_uninstall(app, false);
                }
                if (!app.quiet_uninstall_string.empty() && ImGui::MenuItem("Quiet Uninstall", nullptr, false, !app.is_protected)) {
                    request_uninstall(app, true);
                }
                if (ImGui::MenuItem("WinGet Uninstall (Fallback)", nullptr, false, !app.is_protected && app.hive != RegHive::Portable)) {
                    request_winget_uninstall(app);
                }
                if (app.hive != RegHive::StoreAppX && ImGui::MenuItem("Force Removal (Deep Scan)", nullptr, false, !app.is_protected)) {
                    request_force_remove(app);
                }
                ImGui::Separator();
                if (ImGui::MenuItem(app.is_protected ? "Unprotect App" : "Protect / Lock App")) {
                    toggle_app_protected(app);
                }
                if (!app.is_protected && ImGui::MenuItem(app.selected_batch ? "Remove from Batch" : "Add to Batch (Ctrl+Click)")) {
                    app.selected_batch = !app.selected_batch;
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Open Install Folder", nullptr, false, !app.install_location.empty())) {
                    if (!open_install_folder(app)) push_toast("Install folder does not exist.", kWarning);
                }
                if (ImGui::MenuItem("Copy Install Path", nullptr, false, !app.install_location.empty())) {
                    ImGui::SetClipboardText(app.install_location.c_str());
                    push_toast("Copied install path to clipboard.", kSuccess);
                }
                if (app.hive != RegHive::StoreAppX && app.hive != RegHive::GameLauncher && app.hive != RegHive::PackageManager && app.hive != RegHive::Portable &&
                    ImGui::MenuItem("Jump to Registry Entry")) {
                    open_in_regedit(app.full_reg_path());
                }
                if (ImGui::MenuItem("Copy Uninstall Command", nullptr, false, !app.uninstall_string.empty())) {
                    ImGui::SetClipboardText(app.uninstall_string.c_str());
                    push_toast("Copied uninstall command to clipboard.", kSuccess);
                }
                if (ImGui::MenuItem("Search Online")) search_app_online(app);
                ImGui::EndPopup();
            }

            // Submit inline Uninstall & Force buttons in their own non-overlapping rects
            bool u_click = false, u_hov = false, u_held = false;
            bool f_click = false, f_hov = false, f_held = false;
            bool can_uninst = !app.is_protected && app.hive != RegHive::Portable;
            bool can_force = !app.is_protected && app.hive != RegHive::StoreAppX;

            if (show_inline_btns) {
                ImGui::SetCursorScreenPos(ImVec2(ux, btn_y));
                u_click = ImGui::InvisibleButton("##CardUninst", ImVec2(uninst_w, btn_h));
                u_hov = ImGui::IsItemHovered();
                u_held = ImGui::IsItemActive();
                if (u_hov) {
                    if (can_uninst) {
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    } else {
                        ImGui::SetTooltip("%s", app.is_protected ? "Protected app (unlock in Details)" : "Portable app (use Force)");
                    }
                }

                ImGui::SetCursorScreenPos(ImVec2(fx, btn_y));
                f_click = ImGui::InvisibleButton("##CardForce", ImVec2(force_w, btn_h));
                f_hov = ImGui::IsItemHovered();
                f_held = ImGui::IsItemActive();
                if (f_hov) {
                    if (can_force) {
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    } else {
                        ImGui::SetTooltip("%s", app.is_protected ? "Protected app (unlock in Details)" : "Store App (use Uninstall)");
                    }
                }
            }

            // Close card group so ImGui advances cleanly by exact card_h + card_gap (no SetCursorScreenPos boundary warning)
            ImGui::EndGroup();

            // Smooth card background & border
            float& hover_t = app.hover_anim;
            hover_t = exp_decay(hover_t, (card_hov || u_hov || f_hov || is_selected || is_batch) ? 1.0f : 0.0f, 18.0f, dt);

            ImVec4 bg_col = is_selected
                ? kBgRowSel
                : (is_batch ? ImVec4(acc.x, acc.y, acc.z, 0.14f) : lerp_color(kBgCard, kBgCardHov, hover_t));
            ImVec4 bd_col = (is_selected || is_batch)
                ? ImVec4(acc.x, acc.y, acc.z, 0.72f)
                : lerp_color(kBorderSoft, kBorder, hover_t);

            dl->AddRectFilled(cmin, cmax, color_to_u32(bg_col), 8.0f);
            dl->AddRect(cmin, cmax, color_to_u32(bd_col), 8.0f, 0, 1.0f);

            if (is_selected || is_batch) {
                dl->AddRectFilled(
                    ImVec2(cmin.x + 1.0f, cmin.y + sc(9.0f)),
                    ImVec2(cmin.x + 4.0f, cmax.y - sc(9.0f)),
                    color_to_u32(acc),
                    2.0f
                );
            }

            // Draw inline Uninstall & Force buttons (matching v1.3.6 preview with crisp trash icons on both)
            float right_cursor = right_edge;
            if (show_inline_btns) {
                ImVec4 u_bg = !can_uninst
                    ? ImVec4(acc.x, acc.y, acc.z, 0.22f)
                    : (u_held ? ImVec4(acc.x * 0.88f, acc.y * 0.88f, acc.z * 0.88f, 1.0f) : (u_hov ? accent_hover_color() : acc));
                dl->AddRectFilled(ImVec2(ux, btn_y), ImVec2(ux + uninst_w, btn_y + btn_h), color_to_u32(u_bg), 6.0f);
                ImU32 u_fg = color_to_u32(can_uninst ? kTextOnAccent : kTextMuted);
                draw_vec_icon(dl, VecIcon::Trash, ImVec2(ux + sc(15.0f), btn_y + btn_h * 0.5f), 5.0f * dpi_scale_, u_fg);
                ImVec2 ul_sz = ImGui::CalcTextSize("Uninstall");
                dl->AddText(ImVec2(ux + sc(25.0f), std::floor(btn_y + (btn_h - ul_sz.y) * 0.5f)), u_fg, "Uninstall");

                ImVec4 f_bg = !can_force
                    ? ImVec4(kDanger.x, kDanger.y, kDanger.z, 0.22f)
                    : (f_held ? ImVec4(0.82f, 0.27f, 0.30f, 1.0f) : (f_hov ? ImVec4(0.96f, 0.41f, 0.44f, 1.0f) : ImVec4(0.90f, 0.34f, 0.37f, 0.96f)));
                dl->AddRectFilled(ImVec2(fx, btn_y), ImVec2(fx + force_w, btn_y + btn_h), color_to_u32(f_bg), 6.0f);
                ImU32 f_fg = color_to_u32(can_force ? kTextOnAccent : kTextMuted);
                draw_vec_icon(dl, VecIcon::Trash, ImVec2(fx + sc(15.0f), btn_y + btn_h * 0.5f), 5.0f * dpi_scale_, f_fg);
                ImVec2 fl_sz = ImGui::CalcTextSize("Force");
                dl->AddText(ImVec2(fx + sc(25.0f), std::floor(btn_y + (btn_h - fl_sz.y) * 0.5f)), f_fg, "Force");

                right_cursor = ux - sc(12.0f);
            }

            // Category / Status pill badge
            const char* badge_text = "User App";
            ImVec4 badge_col = kTextMuted;
            if (is_batch) {
                badge_text = "Batch";
                badge_col = acc;
            } else if (app.is_protected) {
                badge_text = "Locked";
                badge_col = kTextMuted;
            } else if (app.is_orphan) {
                badge_text = "Orphan";
                badge_col = kWarning;
            } else if (app.hive == RegHive::StoreAppX) {
                badge_text = "Store App";
                badge_col = kPurple;
            } else if (app.hive == RegHive::GameLauncher) {
                badge_text = "Game";
                badge_col = kSuccess;
            } else if (app.hive == RegHive::PackageManager) {
                badge_text = "PkgMgr";
                badge_col = kCyan;
            } else if (app.hive == RegHive::Portable) {
                badge_text = "Portable";
                badge_col = kTextMuted;
            } else if (app.is_system_component) {
                badge_text = "System";
                badge_col = kTextMuted;
            }

            ImVec2 badge_sz = calc_badge_size(badge_text);
            float bx = right_cursor - badge_sz.x;
            float by = std::floor(cmin.y + (card_h - badge_sz.y) * 0.5f);
            if (bx > cmin.x + sc(160.0f)) {
                draw_pill_badge_at(dl, ImVec2(bx, by), badge_text, badge_col);
                right_cursor = bx - sc(12.0f);
            }

            // Left App Icon
            const float icon_sz = settings_.compact_density ? sc(26.0f) : sc(32.0f);
            const float icon_x = cmin.x + sc(14.0f);
            const float icon_y = std::floor(cmin.y + (card_h - icon_sz) * 0.5f);
            ImTextureID app_tex = icons_ ? icons_->get_app_icon(app) : static_cast<ImTextureID>(0);
            if (app_tex != static_cast<ImTextureID>(0)) {
                dl->AddImage(app_tex, ImVec2(icon_x, icon_y), ImVec2(icon_x + icon_sz, icon_y + icon_sz));
            }

            // Center Text: Line 1 = Bold App Name, Line 2 = Size · Version · installed Date
            const float text_x = icon_x + icon_sz + sc(12.0f);
            const float avail_text_w = std::max(40.0f, right_cursor - text_x);
            const float line_gap = sc(2.0f);
            const float block_h = font_h * 2.0f + line_gap;
            const float line1_y = std::floor(cmin.y + (card_h - block_h) * 0.5f);
            const float line2_y = line1_y + font_h + line_gap;
            const float dot_y = line2_y + font_h * 0.52f;

            if (font_bold_) ImGui::PushFont(font_bold_);
            draw_clipped_text(dl, text_x, line1_y, avail_text_w, color_to_u32(kTextPrimary), app.name);
            if (font_bold_) ImGui::PopFont();

            float mx = text_x;
            float max_x = text_x + avail_text_w;
            bool drew_meta = false;

            auto draw_meta_dot = [&]() {
                if (!drew_meta) return;
                if (mx + sc(14.0f) < max_x) {
                    dl->AddCircleFilled(ImVec2(mx + sc(6.0f), dot_y), 1.5f * dpi_scale_, color_to_u32(kTextDim));
                    mx += sc(13.0f);
                }
            };

            if (!app.formatted_size.empty() && app.formatted_size != "-") {
                ImVec4 sz_col = kTextMuted;
                if (app.estimated_size_kb >= 10ULL * 1024ULL * 1024ULL) sz_col = kWarning;
                else if (app.estimated_size_kb >= 1024ULL * 1024ULL) sz_col = kCyan;
                ImVec2 ssz = ImGui::CalcTextSize(app.formatted_size.c_str());
                if (mx + ssz.x <= max_x) {
                    dl->AddText(ImVec2(mx, line2_y), color_to_u32(sz_col), app.formatted_size.c_str());
                    mx += ssz.x;
                    drew_meta = true;
                }
            }

            if (!app.version.empty() && mx + sc(24.0f) < max_x) {
                draw_meta_dot();
                std::string ver_s = format_version_display(app.version);
                ImVec2 vsz = ImGui::CalcTextSize(ver_s.c_str());
                if (mx + vsz.x <= max_x) {
                    dl->AddText(ImVec2(mx, line2_y), color_to_u32(kTextMuted), ver_s.c_str());
                    mx += vsz.x;
                    drew_meta = true;
                } else {
                    draw_clipped_text(dl, mx, line2_y, max_x - mx, color_to_u32(kTextMuted), ver_s);
                    mx = max_x;
                    drew_meta = true;
                }
            }

            if (!app.formatted_date.empty() && app.formatted_date != "-" && mx + sc(40.0f) < max_x) {
                draw_meta_dot();
                std::string date_s = "installed " + app.formatted_date;
                draw_clipped_text(dl, mx, line2_y, max_x - mx, color_to_u32(kTextMuted), date_s);
                drew_meta = true;
            } else if (!drew_meta && !app.publisher.empty()) {
                draw_clipped_text(dl, mx, line2_y, max_x - mx, color_to_u32(kTextMuted), app.publisher);
            }

            // Trigger inline button or card click actions cleanly
            if (u_click && can_uninst) {
                request_uninstall(app, false);
            } else if (f_click && can_force) {
                request_force_remove(app);
            } else if (card_clicked) {
                if (ImGui::IsMouseDoubleClicked(0)) {
                    if (settings_.double_click_uninstall) {
                        request_uninstall(app, false);
                    } else if (!is_selected) {
                        has_dropped_app_ = false;
                        select_app_id(app.id);
                        sync_note_buffer(app.id);
                        start_signature_check(app);
                    }
                } else if (ImGui::GetIO().KeyCtrl) {
                    if (app.is_protected) {
                        push_toast(app.name + " is Protected (cannot batch-select).", kWarning);
                    } else {
                        app.selected_batch = !app.selected_batch;
                    }
                } else {
                    has_dropped_app_ = false;
                    select_app_id(is_selected ? "" : app.id);
                    if (!selected_id_.empty()) {
                        sync_note_buffer(app.id);
                        start_signature_check(app);
                    }
                }
            }

            ImGui::PopID();
        }
    }

    ImGui::PopStyleVar();
    ImGui::EndChild();
}

void AppUI::draw_details_drawer(float drawer_width, float full_drawer_width, float bottom_reserve) {
    const std::string& active_id = selected_id_.empty() ? last_selected_id_ : selected_id_;
    InstalledApp* sel = nullptr;
    if (has_dropped_app_ && dropped_app_.id == active_id) {
        sel = &dropped_app_;
    } else if (!active_id.empty()) {
        for (auto& a : apps_) {
            if (a.id == active_id) {
                sel = &a;
                break;
            }
        }
    }

    float h = std::max(sc(120.0f), ImGui::GetContentRegionAvail().y - bottom_reserve);

    ImVec2 div_pos = ImGui::GetCursorScreenPos();
    const bool can_resize_drawer = (drawer_width >= full_drawer_width - 1.5f);
    if (can_resize_drawer) {
        ImGui::SetCursorScreenPos(ImVec2(div_pos.x - 3.0f, div_pos.y));
        ImGui::InvisibleButton("##DrawerSplitter", ImVec2(6.0f, h));
        bool sp_hov = ImGui::IsItemHovered();
        bool sp_act = ImGui::IsItemActive();
        if (sp_hov || sp_act) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        }
        if (sp_hov && ImGui::IsMouseDoubleClicked(0)) {
            drawer_user_width_ = 395.0f;
            persist_settings();
        } else if (sp_act && ImGui::GetIO().MouseDelta.x != 0.0f) {
            drawer_user_width_ -= ImGui::GetIO().MouseDelta.x / dpi_scale_;
            drawer_user_width_ = std::clamp(drawer_user_width_, 310.0f, 520.0f);
        }
        if (ImGui::IsItemDeactivated()) {
            persist_settings();
        }
        float dt_s = std::clamp(ImGui::GetIO().DeltaTime, 0.001f, 0.05f);
        splitter_hover_ = exp_decay(splitter_hover_, (sp_hov || sp_act) ? 1.0f : 0.0f, 18.0f, dt_s);
        ImGui::SetCursorScreenPos(div_pos);
    }
    ImVec4 div_col = lerp_color(kDivider, accent_color(), splitter_hover_ * 0.85f);
    float div_x = std::floor(div_pos.x) + 0.5f;
    ImGui::GetWindowDrawList()->AddLine(
        ImVec2(div_x, div_pos.y),
        ImVec2(div_x, div_pos.y + h),
        color_to_u32(div_col),
        splitter_hover_ > 0.1f ? 2.0f : 1.0f
    );

    const bool is_sliding = (drawer_width < full_drawer_width - 1.5f);
    ImGuiWindowFlags drawer_flags = ImGuiWindowFlags_None;
    if (is_sliding) {
        drawer_flags |= ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    }

    const float pad_x = sc(16.0f);
    const float pad_y = sc(14.0f);
    const float content_w = std::max(sc(180.0f), full_drawer_width - pad_x * 2.0f);

    float open_alpha = std::clamp(drawer_spring_.value, 0.0f, 1.0f);
    float combined_alpha = open_alpha * std::clamp(drawer_content_alpha_, 0.0f, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, combined_alpha);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad_x, pad_y));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kBgDrawer);
    ImGui::BeginChild("##DetailsDrawer", ImVec2(drawer_width, h), ImGuiChildFlags_AlwaysUseWindowPadding, drawer_flags);
    if (!sel) {
        ImGui::EndChild();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
        return;
    }

    sync_note_buffer(sel->id);
    start_signature_check(*sel);

    // Top-right close button anchored to stable layout width
    const float close_sz = sc(24.0f);
    const ImVec2 header_start = ImGui::GetCursorPos();
    ImGui::SetCursorPos(ImVec2(pad_x + content_w - close_sz, pad_y));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 1.0f, 1.0f, 0.08f));
    if (ImGui::Button("x##CloseDrawer", ImVec2(close_sz, close_sz))) {
        flush_dirty_note();
        select_app_id("");
        has_dropped_app_ = false;
    }
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar();

    ImGui::SetCursorPos(header_start);

    const float icon_sz = sc(38.0f);
    ImTextureID sel_tex = icons_ ? icons_->get_app_icon(*sel) : static_cast<ImTextureID>(0);
    if (sel_tex != static_cast<ImTextureID>(0)) {
        ImVec2 ip = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddImage(sel_tex, ip, ImVec2(ip.x + icon_sz, ip.y + icon_sz));
        ImGui::Dummy(ImVec2(icon_sz, icon_sz));
        ImGui::SameLine(0.0f, sc(12.0f));
    }

    ImGui::BeginGroup();
    const float text_start_x = ImGui::GetCursorPos().x;
    const float hdr_wrap_x = pad_x + content_w - close_sz - sc(8.0f);
    ImGui::PushTextWrapPos(std::max(text_start_x + sc(80.0f), hdr_wrap_x));

    if (font_bold_) ImGui::PushFont(font_bold_);
    ImGui::TextColored(kTextPrimary, "%s", sel->name.c_str());
    if (font_bold_) ImGui::PopFont();

    std::string ver_disp = format_version_display(sel->version);
    std::string subline;
    if (!sel->publisher.empty() && !ver_disp.empty()) {
        subline = sel->publisher + "  -  " + ver_disp;
    } else if (!sel->publisher.empty()) {
        subline = sel->publisher;
    } else if (!ver_disp.empty()) {
        subline = ver_disp;
    }
    if (!subline.empty()) {
        ImGui::TextColored(kTextMuted, "%s", subline.c_str());
    }
    ImGui::PopTextWrapPos();
    ImGui::EndGroup();

    ImGui::Spacing();
    auto sig_it = sig_cache_.find(sel->id);
    if (sig_it != sig_cache_.end()) {
        if (sig_it->second.valid) {
            ImVec2 cp = ImGui::GetCursorScreenPos();
            float lh = ImGui::GetTextLineHeight();
            draw_vec_icon(ImGui::GetWindowDrawList(), VecIcon::Check, ImVec2(cp.x + sc(6.0f), cp.y + lh * 0.5f), 5.5f * dpi_scale_, color_to_u32(kSuccess));
            ImGui::Dummy(ImVec2(sc(14.0f), lh));
            ImGui::SameLine(0.0f, sc(4.0f));
            ImGui::TextColored(kSuccess, "%s", sig_it->second.status.c_str());
        } else {
            ImGui::TextColored(kTextMuted, "%s", sig_it->second.status.c_str());
        }
    } else if (sig_checking_id_ == sel->id) {
        ImGui::TextColored(kTextDim, "Verifying signature...");
    }

    ImGui::Spacing();

    // Clean 2-column x 3-row Action Grid (every button label fits cleanly at all widths & DPIs)
    const ImVec4 acc = accent_color();
    const float gap = sc(7.0f);
    const float col_w = std::floor((content_w - gap) * 0.5f);
    const float btn_h_pri = sc(30.0f);
    const float btn_h_sec = sc(28.0f);

    bool can_uninstall = !sel->is_protected && !has_dropped_app_ && sel->hive != RegHive::Portable;
    if (!can_uninstall) ImGui::BeginDisabled();
    ImGui::PushStyleColor(ImGuiCol_Button, acc);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, accent_hover_color());
    ImGui::PushStyleColor(ImGuiCol_Border, acc);
    ImGui::PushStyleColor(ImGuiCol_Text, kTextOnAccent);
    if (ImGui::Button("Uninstall", ImVec2(col_w, btn_h_pri))) {
        request_uninstall(*sel, false);
    }
    ImGui::PopStyleColor(4);
    if (!can_uninstall) ImGui::EndDisabled();

    ImGui::SameLine(0.0f, gap);
    bool can_force = !sel->is_protected && sel->hive != RegHive::StoreAppX;
    if (!can_force) ImGui::BeginDisabled();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.165f, 0.098f, 0.118f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.240f, 0.125f, 0.145f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(kDanger.x, kDanger.y, kDanger.z, 0.80f));
    ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
    if (ImGui::Button("Force Remove", ImVec2(col_w, btn_h_pri))) {
        request_force_remove(*sel);
    }
    ImGui::PopStyleColor(4);
    if (!can_force) ImGui::EndDisabled();

    if (sel->hive == RegHive::StoreAppX) ImGui::BeginDisabled();
    if (ImGui::Button("Scan Leftovers", ImVec2(col_w, btn_h_sec))) {
        start_leftover_scan(*sel, false);
    }
    if (sel->hive == RegHive::StoreAppX) ImGui::EndDisabled();

    ImGui::SameLine(0.0f, gap);
    bool can_winget = !sel->is_protected && !has_dropped_app_ && sel->hive != RegHive::Portable;
    if (!can_winget) ImGui::BeginDisabled();
    if (ImGui::Button("WinGet Remove", ImVec2(col_w, btn_h_sec))) {
        request_winget_uninstall(*sel);
    }
    if (!can_winget) ImGui::EndDisabled();

    if (has_dropped_app_) ImGui::BeginDisabled();
    if (ImGui::Button(sel->is_protected ? "Unlock App" : "Protect App", ImVec2(col_w, btn_h_sec))) {
        toggle_app_protected(*sel);
    }
    if (has_dropped_app_) ImGui::EndDisabled();

    ImGui::SameLine(0.0f, gap);
    if (sel->install_location.empty()) ImGui::BeginDisabled();
    if (ImGui::Button("Open Folder", ImVec2(col_w, btn_h_sec))) {
        if (!open_install_folder(*sel)) push_toast("Folder not found on disk.", kWarning);
    }
    if (sel->install_location.empty()) ImGui::EndDisabled();

    // Fixed-width pixel-snapped hairline divider
    ImGui::Dummy(ImVec2(0.0f, sc(8.0f)));
    ImVec2 dp1 = ImGui::GetCursorScreenPos();
    float dp1_y = std::floor(dp1.y) + 0.5f;
    ImGui::GetWindowDrawList()->AddLine(ImVec2(std::floor(dp1.x), dp1_y), ImVec2(std::ceil(dp1.x + content_w), dp1_y), color_to_u32(kDivider), 1.0f);
    ImGui::Dummy(ImVec2(0.0f, sc(8.0f)));

    if (ImGui::BeginTable("##DrawerMeta", 2, ImGuiTableFlags_None, ImVec2(content_w, 0.0f))) {
        ImGui::TableSetupColumn("Key", ImGuiTableColumnFlags_WidthFixed, sc(96.0f));
        ImGui::TableSetupColumn("Val", ImGuiTableColumnFlags_WidthStretch);

        auto kv_row = [](const char* k, const std::string& v) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextColored(kTextMuted, "- %s", k);
            ImGui::TableNextColumn();
            ImGui::TextWrapped("%s", v.empty() ? "-" : v.c_str());
        };

        kv_row("Type:", sel->hive_label());
        kv_row("Installed:", sel->formatted_date);
        kv_row(sel->size_from_disk ? "Size (disk):" : "Size:", sel->formatted_size);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextColored(kTextMuted, "- Location:");
        ImGui::TableNextColumn();
        if (sel->install_location.empty()) {
            ImGui::TextColored(kTextDim, "-");
        } else {
            ImGui::PushStyleColor(ImGuiCol_Text, accent_color());
            ImGui::TextWrapped("%s", sel->install_location.c_str());
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                ImGui::SetTooltip("Click to open folder in Explorer");
                if (ImGui::IsMouseClicked(0)) {
                    if (!open_install_folder(*sel)) push_toast("Folder not found on disk.", kWarning);
                }
            }
        }

        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(kTextMuted, "- Note:");
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
        if (ImGui::InputTextWithHint("##AppNote", "Add custom note...", note_buf_, sizeof(note_buf_))) {
            note_dirty_ = true;
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            flush_dirty_note();
        }
        ImGui::PopStyleColor(2);
        ImGui::EndTable();
    }

    ImGui::Dummy(ImVec2(0.0f, sc(8.0f)));
    ImVec2 dp2 = ImGui::GetCursorScreenPos();
    float dp2_y = std::floor(dp2.y) + 0.5f;
    ImGui::GetWindowDrawList()->AddLine(ImVec2(std::floor(dp2.x), dp2_y), ImVec2(std::ceil(dp2.x + content_w), dp2_y), color_to_u32(kDivider), 1.0f);
    ImGui::Dummy(ImVec2(0.0f, sc(8.0f)));

    if (ImGui::TreeNodeEx("Registry keys", ImGuiTreeNodeFlags_SpanAvailWidth)) {
        ImGui::Spacing();
        ImGui::PushTextWrapPos(pad_x + content_w);
        ImGui::TextUnformatted(sel->full_reg_path().c_str());
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        bool can_reg = (sel->hive != RegHive::StoreAppX && sel->hive != RegHive::GameLauncher && sel->hive != RegHive::PackageManager && sel->hive != RegHive::Portable && !has_dropped_app_);
        if (can_reg && ImGui::Button("Open in Regedit", ImVec2(sc(136.0f), sc(26.0f)))) {
            open_in_regedit(sel->full_reg_path());
        }
        ImGui::TreePop();
    }

    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

void AppUI::draw_batch_bar(float batch_bar_height) {
    const ImVec4 acc = accent_color();
    int selected = 0;
    uint64_t batch_kb = 0;
    for (const auto& a : apps_) {
        if (a.selected_batch && !a.is_protected) {
            ++selected;
            batch_kb += a.estimated_size_kb;
        }
    }
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kBgControl);
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(acc.x, acc.y, acc.z, 0.55f));
    ImGui::BeginChild("##BatchBar", ImVec2(0.0f, batch_bar_height), ImGuiChildFlags_Borders);

    ImGui::AlignTextToFramePadding();
    if (batch_kb > 0) {
        ImGui::TextColored(kTextPrimary, "%d selected  (%s)", selected, format_size_kb(batch_kb).c_str());
    } else {
        ImGui::TextColored(kTextPrimary, "%d selected", selected);
    }
    ImGui::SameLine(0.0f, 16.0f);
    if (ImGui::Checkbox("Quiet mode (try silent flags)", &settings_.quiet_batch)) persist_settings();

    float right_x = ImGui::GetWindowWidth() - sc(246.0f);
    if (right_x > sc(340.0f)) ImGui::SameLine(right_x);

    ImGui::PushStyleColor(ImGuiCol_Button, kDanger);
    if (ImGui::Button("Uninstall Selected", ImVec2(sc(142.0f), sc(26.0f)))) start_batch_uninstall();
    ImGui::PopStyleColor();

    ImGui::SameLine();
    if (ImGui::Button("Clear", ImVec2(sc(76.0f), sc(26.0f)))) {
        for (auto& a : apps_) a.selected_batch = false;
    }

    ImGui::EndChild();
    ImGui::PopStyleColor(2);
}

void AppUI::draw_startup_view(float bottom_reserve) {
    float h = std::max(120.0f, ImGui::GetContentRegionAvail().y - bottom_reserve);
    ImGui::BeginChild("##StartupPane", ImVec2(0.0f, h), ImGuiChildFlags_None);

    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(kTextPrimary, "Windows Startup Entries (%zu)", startup_items_.size());
    ImGui::SameLine();
    ImGui::TextColored(kTextMuted, "  Toggle checkboxes to enable/disable on logon.");
    ImGui::Spacing();

    std::vector<int> vis;
    vis.reserve(startup_items_.size());
    for (int i = 0; i < static_cast<int>(startup_items_.size()); ++i) {
        if (search_buf_[0] == '\0' || icontains(startup_items_[i].name, search_buf_) || icontains(startup_items_[i].command, search_buf_)) {
            vis.push_back(i);
        }
    }

    if (vis.empty() && !is_scanning_startup_) {
        ImGui::Spacing();
        ImGui::TextColored(kTextMuted, startup_items_.empty() ? "No startup entries detected." : "No startup entries match your filter.");
        ImGui::EndChild();
        return;
    }

    ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerH;
    if (ImGui::BeginTable("##StartupTable", 5, flags)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("On",       ImGuiTableColumnFlags_WidthFixed, sc(36.0f));
        ImGui::TableSetupColumn("Name",     ImGuiTableColumnFlags_WidthStretch, 0.24f);
        ImGui::TableSetupColumn("Location", ImGuiTableColumnFlags_WidthFixed, sc(120.0f));
        ImGui::TableSetupColumn("Command",  ImGuiTableColumnFlags_WidthStretch, 0.56f);
        ImGui::TableSetupColumn("Action",   ImGuiTableColumnFlags_WidthFixed, sc(70.0f));
        ImGui::TableHeadersRow();

        int delete_idx = -1;
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(vis.size()));
        while (clipper.Step()) {
            for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; ++r) {
                int idx = vis[r];
                auto& item = startup_items_[idx];
                ImGui::TableNextRow();
                ImGui::PushID(idx);

                ImGui::TableNextColumn();
                bool en = item.enabled;
                if (ImGui::Checkbox("##en", &en)) {
                    if (set_startup_item_enabled(item, en)) push_toast((en ? "Enabled: " : "Disabled: ") + item.name, kSuccess);
                    else push_toast("Failed to toggle startup entry (try Admin).", kDanger);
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
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(kDanger.x, kDanger.y, kDanger.z, 0.16f));
                ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(kDanger.x, kDanger.y, kDanger.z, 0.65f));
                ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
                if (ImGui::Button("Delete", ImVec2(sc(60.0f), 0.0f))) delete_idx = idx;
                ImGui::PopStyleColor(3);
                ImGui::PopID();
            }
        }

        if (delete_idx >= 0 && !is_deleting_tool_item_) {
            StartupItem target = startup_items_[delete_idx];
            is_deleting_tool_item_ = true;
            tool_delete_is_ext_ = false;
            tool_delete_label_ = target.name;
            tool_delete_history_target_ = target.name;
            tool_delete_future_ = std::async(std::launch::async, [target = std::move(target)]() {
                return delete_startup_item(target);
            });
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();
}

void AppUI::draw_extensions_view(float bottom_reserve) {
    float h = std::max(120.0f, ImGui::GetContentRegionAvail().y - bottom_reserve);
    ImGui::BeginChild("##ExtPane", ImVec2(0.0f, h), ImGuiChildFlags_None);

    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(kTextPrimary, "Browser Extensions (%zu)", extensions_.size());
    ImGui::SameLine();
    ImGui::TextColored(kTextMuted, "  Close the browser before removing an extension.");
    ImGui::Spacing();

    std::vector<int> vis;
    vis.reserve(extensions_.size());
    for (int i = 0; i < static_cast<int>(extensions_.size()); ++i) {
        if (search_buf_[0] == '\0' || icontains(extensions_[i].name, search_buf_) || icontains(extensions_[i].browser, search_buf_)) {
            vis.push_back(i);
        }
    }

    if (vis.empty() && !is_scanning_ext_) {
        ImGui::Spacing();
        ImGui::TextColored(kTextMuted, extensions_.empty() ? "No browser extensions found." : "No browser extensions match your filter.");
        ImGui::EndChild();
        return;
    }

    ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerH;
    if (ImGui::BeginTable("##ExtTable", 5, flags)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Browser", ImGuiTableColumnFlags_WidthFixed, sc(92.0f));
        ImGui::TableSetupColumn("Name",    ImGuiTableColumnFlags_WidthStretch, 0.42f);
        ImGui::TableSetupColumn("Version", ImGuiTableColumnFlags_WidthFixed, sc(88.0f));
        ImGui::TableSetupColumn("ID",      ImGuiTableColumnFlags_WidthStretch, 0.36f);
        ImGui::TableSetupColumn("Action",  ImGuiTableColumnFlags_WidthFixed, sc(76.0f));
        ImGui::TableHeadersRow();

        int remove_idx = -1;
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(vis.size()));
        while (clipper.Step()) {
            for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; ++r) {
                int idx = vis[r];
                const auto& ext = extensions_[idx];
                ImGui::TableNextRow();
                ImGui::PushID(idx);

                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(accent_color(), "%s", ext.browser.c_str());

                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(ext.name.c_str());

                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(kTextMuted, "%s", ext.version.empty() ? "-" : ext.version.c_str());

                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(kTextDim, "%s", ext.id.c_str());

                ImGui::TableNextColumn();
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(kDanger.x, kDanger.y, kDanger.z, 0.16f));
                ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(kDanger.x, kDanger.y, kDanger.z, 0.65f));
                ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
                if (ImGui::Button("Remove", ImVec2(sc(66.0f), 0.0f))) remove_idx = idx;
                ImGui::PopStyleColor(3);
                ImGui::PopID();
            }
        }

        if (remove_idx >= 0 && !is_deleting_tool_item_) {
            BrowserExtension ext = extensions_[remove_idx];
            bool use_bin = settings_.use_recycle_bin;
            is_deleting_tool_item_ = true;
            tool_delete_is_ext_ = true;
            tool_delete_label_ = ext.name;
            tool_delete_history_target_ = ext.browser + ": " + ext.name;
            tool_delete_future_ = std::async(std::launch::async, [ext = std::move(ext), use_bin]() {
                return remove_browser_extension(ext, use_bin);
            });
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();
}

void AppUI::draw_snapshots_view(float bottom_reserve) {
    const ImVec4 acc = accent_color();
    float h = std::max(120.0f, ImGui::GetContentRegionAvail().y - bottom_reserve);
    ImGui::BeginChild("##SnapPane", ImVec2(0.0f, h), ImGuiChildFlags_None);

    ImGui::PushStyleColor(ImGuiCol_Button, acc);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, accent_hover_color());
    ImGui::PushStyleColor(ImGuiCol_Text, kTextOnAccent);
    if (is_capturing_snap_) ImGui::BeginDisabled();
    if (ImGui::Button("1. Take Pre-Install Snapshot", ImVec2(sc(196.0f), sc(28.0f)))) start_snapshot_capture(false);
    ImGui::PopStyleColor(3);

    ImGui::SameLine();
    if (!baseline_snap_.valid) ImGui::BeginDisabled();
    if (ImGui::Button("2. Compare After Install", ImVec2(sc(176.0f), sc(28.0f)))) start_snapshot_capture(true);
    if (!baseline_snap_.valid) ImGui::EndDisabled();
    if (is_capturing_snap_) ImGui::EndDisabled();

    ImGui::SameLine(0.0f, sc(12.0f));
    if (live_tracer_.is_running()) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(kDanger.x, kDanger.y, kDanger.z, 0.22f));
        ImGui::PushStyleColor(ImGuiCol_Border, kDanger);
        ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
        if (ImGui::Button("Stop Live Trace", ImVec2(sc(138.0f), sc(28.0f)))) {
            live_tracer_.stop();
            push_toast("Real-time install tracer stopped.", kTextMuted);
        }
        ImGui::PopStyleColor(3);
    } else {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(kSuccess.x, kSuccess.y, kSuccess.z, 0.16f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(kSuccess.x, kSuccess.y, kSuccess.z, 0.65f));
        ImGui::PushStyleColor(ImGuiCol_Text, kSuccess);
        if (ImGui::Button("Start Live Trace", ImVec2(sc(138.0f), sc(28.0f)))) {
            snap_diff_items_.clear();
            if (live_tracer_.start()) {
                push_toast("Live install tracer watching files & registry...", kSuccess);
            } else {
                push_toast("Failed to start live tracer.", kDanger);
            }
        }
        ImGui::PopStyleColor(3);
    }

    int sel_count = 0;
    for (const auto& item : snap_diff_items_) if (item.selected) ++sel_count;

    if (sel_count > 0) {
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, kDanger);
        char lbl[48];
        std::snprintf(lbl, sizeof(lbl), "Remove Added (%d)", sel_count);
        if (is_cleaning_items_) ImGui::BeginDisabled();
        if (ImGui::Button(is_cleaning_items_ ? "Cleaning..." : lbl, ImVec2(sc(146.0f), sc(28.0f)))) {
            if (live_tracer_.is_running()) live_tracer_.stop();
            start_async_cleanup(snap_diff_items_, "Snapshot Clean", std::to_string(sel_count) + " tracked items", false);
        }
        if (is_cleaning_items_) ImGui::EndDisabled();
        ImGui::PopStyleColor();
    }

    ImGui::Spacing();
    if (live_tracer_.is_running()) {
        ImGui::TextColored(kSuccess, "LIVE TRACE ACTIVE: Watching Program Files, AppData, ProgramData, HKCU/HKLM Software (%zu events captured).",
                           snap_diff_items_.size());
    } else if (baseline_snap_.valid) {
        ImGui::TextColored(kSuccess, "Baseline snapshot taken at %s (%zu paths, %zu registry keys tracked).",
                           baseline_snap_.timestamp.c_str(), baseline_snap_.fs_entries.size(), baseline_snap_.reg_entries.size());
    } else {
        ImGui::TextColored(kTextMuted, "Take a snapshot before installing an app, or click Start Live Trace to capture added folders & registry keys in real time.");
    }
    ImGui::Spacing();

    std::vector<int> vis;
    vis.reserve(snap_diff_items_.size());
    for (int i = 0; i < static_cast<int>(snap_diff_items_.size()); ++i) {
        if (search_buf_[0] == '\0' || icontains(snap_diff_items_[i].path, search_buf_) || icontains(snap_diff_items_[i].detail, search_buf_)) {
            vis.push_back(i);
        }
    }

    ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerH;
    if (ImGui::BeginTable("##SnapTable", 4, flags)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("##Sel",   ImGuiTableColumnFlags_WidthFixed, sc(28.0f));
        ImGui::TableSetupColumn("Kind",    ImGuiTableColumnFlags_WidthFixed, sc(64.0f));
        ImGui::TableSetupColumn("Path",    ImGuiTableColumnFlags_WidthStretch, 0.72f);
        ImGui::TableSetupColumn("Context", ImGuiTableColumnFlags_WidthStretch, 0.28f);
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(vis.size()));
        while (clipper.Step()) {
            for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; ++r) {
                int idx = vis[r];
                auto& item = snap_diff_items_[idx];
                ImGui::TableNextRow();
                ImGui::PushID(idx);

                ImGui::TableNextColumn();
                ImGui::Checkbox("##ssel", &item.selected);

                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                const char* tag = (item.kind == LeftoverKind::RegistryKey) ? "[REG]" :
                                  (item.kind == LeftoverKind::Directory) ? "[DIR]" : "[FILE]";
                ImGui::TextColored(item.kind == LeftoverKind::RegistryKey ? kWarning : acc, "%s", tag);

                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(item.path.c_str());

                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(kTextMuted, "%s", item.detail.c_str());

                ImGui::PopID();
            }
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();
}

void AppUI::draw_features_view(float bottom_reserve) {
    const ImVec4 acc = accent_color();
    float h = std::max(120.0f, ImGui::GetContentRegionAvail().y - bottom_reserve);
    ImGui::BeginChild("##FeaturesPane", ImVec2(0.0f, h), ImGuiChildFlags_None);

    auto sub_btn = [&](const char* lbl, int idx) {
        bool act = (features_subtab_ == idx);
        ImGui::PushStyleColor(ImGuiCol_Button, act ? acc : kBgControl);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, act ? accent_hover_color() : kBgControlHov);
        ImGui::PushStyleColor(ImGuiCol_Text, act ? kTextOnAccent : kTextMuted);
        if (ImGui::Button(lbl, ImVec2(0.0f, sc(26.0f)))) features_subtab_ = idx;
        ImGui::PopStyleColor(3);
    };

    char f_lbl[48], p_lbl[48];
    std::snprintf(f_lbl, sizeof(f_lbl), "Optional Features (%zu)", win_features_.size());
    std::snprintf(p_lbl, sizeof(p_lbl), "Provisioned AppX (%zu)", prov_appx_.size());
    sub_btn(f_lbl, 0);
    ImGui::SameLine(0.0f, 6.0f);
    sub_btn(p_lbl, 1);

    ImGui::SameLine(0.0f, sc(14.0f));
    ImGui::AlignTextToFramePadding();
    if (is_scanning_features_) {
        ImGui::TextColored(acc, "Querying Windows features & provisioned packages...");
    } else if (is_running_feature_op_) {
        ImGui::TextColored(kWarning, "Applying: %s...", feature_op_label_.c_str());
    } else if (!is_admin_) {
        ImGui::TextColored(kWarning, "Admin privileges required to modify Windows Features or Provisioned AppX.");
    } else {
        ImGui::TextColored(kTextMuted, "Filter using the top search bar (Ctrl+F).");
    }

    ImGui::Spacing();

    ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerH;
    if (features_subtab_ == 0) {
        std::vector<int> vis;
        vis.reserve(win_features_.size());
        for (int i = 0; i < static_cast<int>(win_features_.size()); ++i) {
            if (search_buf_[0] == '\0' || icontains(win_features_[i].name, search_buf_) || icontains(win_features_[i].state, search_buf_)) {
                vis.push_back(i);
            }
        }
        if (vis.empty() && !is_scanning_features_) {
            ImGui::TextColored(kTextMuted, win_features_.empty() ? "No optional features loaded (run as Admin)." : "No optional features match your filter.");
            ImGui::EndChild();
            return;
        }
        if (ImGui::BeginTable("##WinFeatTable", 3, flags)) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Feature Name", ImGuiTableColumnFlags_WidthStretch, 0.68f);
            ImGui::TableSetupColumn("State",        ImGuiTableColumnFlags_WidthFixed,   sc(130.0f));
            ImGui::TableSetupColumn("Action",       ImGuiTableColumnFlags_WidthFixed,   sc(96.0f));
            ImGui::TableHeadersRow();

            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(vis.size()));
            while (clipper.Step()) {
                for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; ++r) {
                    int idx = vis[r];
                    const auto& f = win_features_[idx];
                    ImGui::TableNextRow();
                    ImGui::PushID(idx);

                    ImGui::TableNextColumn();
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(f.enabled ? kTextPrimary : kTextMuted, "%s", f.name.c_str());

                    ImGui::TableNextColumn();
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(f.enabled ? kSuccess : kTextDim, "%s", f.state.c_str());

                    ImGui::TableNextColumn();
                    bool disabled = is_running_feature_op_ || !is_admin_;
                    if (disabled) ImGui::BeginDisabled();
                    if (f.enabled) {
                        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(kDanger.x, kDanger.y, kDanger.z, 0.16f));
                        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(kDanger.x, kDanger.y, kDanger.z, 0.65f));
                        ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
                        if (ImGui::Button("Disable", ImVec2(sc(82.0f), 0.0f))) {
                            is_running_feature_op_ = true;
                            feature_op_label_ = "Disable " + f.name;
                            std::string fname = f.name;
                            feature_op_future_ = std::async(std::launch::async, [fname]() {
                                std::string err;
                                bool ok = set_windows_feature_enabled(fname, false, err);
                                return std::make_pair(ok, err);
                            });
                        }
                        ImGui::PopStyleColor(3);
                    } else {
                        if (ImGui::Button("Enable", ImVec2(sc(82.0f), 0.0f))) {
                            is_running_feature_op_ = true;
                            feature_op_label_ = "Enable " + f.name;
                            std::string fname = f.name;
                            feature_op_future_ = std::async(std::launch::async, [fname]() {
                                std::string err;
                                bool ok = set_windows_feature_enabled(fname, true, err);
                                return std::make_pair(ok, err);
                            });
                        }
                    }
                    if (disabled) ImGui::EndDisabled();
                    ImGui::PopID();
                }
            }
            ImGui::EndTable();
        }
    } else {
        std::vector<int> vis;
        vis.reserve(prov_appx_.size());
        for (int i = 0; i < static_cast<int>(prov_appx_.size()); ++i) {
            if (search_buf_[0] == '\0' || icontains(prov_appx_[i].display_name, search_buf_) || icontains(prov_appx_[i].package_name, search_buf_)) {
                vis.push_back(i);
            }
        }
        if (vis.empty() && !is_scanning_features_) {
            ImGui::TextColored(kTextMuted, prov_appx_.empty() ? "No provisioned AppX packages loaded (run as Admin)." : "No provisioned packages match your filter.");
            ImGui::EndChild();
            return;
        }
        if (ImGui::BeginTable("##ProvAppxTable", 4, flags)) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Display Name", ImGuiTableColumnFlags_WidthStretch, 0.34f);
            ImGui::TableSetupColumn("Package Name", ImGuiTableColumnFlags_WidthStretch, 0.46f);
            ImGui::TableSetupColumn("Version",      ImGuiTableColumnFlags_WidthFixed,   sc(116.0f));
            ImGui::TableSetupColumn("Action",       ImGuiTableColumnFlags_WidthFixed,   sc(86.0f));
            ImGui::TableHeadersRow();

            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(vis.size()));
            while (clipper.Step()) {
                for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; ++r) {
                    int idx = vis[r];
                    const auto& p = prov_appx_[idx];
                    ImGui::TableNextRow();
                    ImGui::PushID(idx);

                    ImGui::TableNextColumn();
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextUnformatted(p.display_name.c_str());

                    ImGui::TableNextColumn();
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(kTextMuted, "%s", p.package_name.c_str());

                    ImGui::TableNextColumn();
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(kTextDim, "%s", p.version.empty() ? "-" : p.version.c_str());

                    ImGui::TableNextColumn();
                    bool disabled = is_running_feature_op_ || !is_admin_;
                    if (disabled) ImGui::BeginDisabled();
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(kDanger.x, kDanger.y, kDanger.z, 0.16f));
                    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(kDanger.x, kDanger.y, kDanger.z, 0.65f));
                    ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
                    if (ImGui::Button("Remove", ImVec2(sc(74.0f), 0.0f))) {
                        is_running_feature_op_ = true;
                        feature_op_label_ = "Remove " + p.display_name;
                        std::string pkg = p.package_name;
                        feature_op_future_ = std::async(std::launch::async, [pkg]() {
                            std::string err;
                            bool ok = remove_provisioned_appx(pkg, err);
                            return std::make_pair(ok, err);
                        });
                    }
                    ImGui::PopStyleColor(3);
                    if (disabled) ImGui::EndDisabled();
                    ImGui::PopID();
                }
            }
            ImGui::EndTable();
        }
    }

    ImGui::EndChild();
}

void AppUI::draw_junk_view(float dt, float bottom_reserve) {
    const ImVec4 acc = accent_color();
    float h = std::max(120.0f, ImGui::GetContentRegionAvail().y - bottom_reserve);
    ImGui::BeginChild("##JunkPane", ImVec2(0.0f, h), ImGuiChildFlags_None);

    ImGui::PushStyleColor(ImGuiCol_Button, acc);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, accent_hover_color());
    ImGui::PushStyleColor(ImGuiCol_Text, kTextOnAccent);
    if (is_scanning_junk_ || is_cleaning_items_) {
        ImGui::BeginDisabled();
        ImGui::Button(is_cleaning_items_ ? "Cleaning..." : "Scanning...", ImVec2(sc(168.0f), sc(28.0f)));
        ImGui::EndDisabled();
    } else if (ImGui::Button("Scan Junk & Registry", ImVec2(sc(168.0f), sc(28.0f)))) {
        start_junk_scan();
    }
    ImGui::PopStyleColor(3);

    int sel_count = 0;
    int file_count = 0;
    int reg_count = 0;
    for (const auto& j : junk_items_) {
        if (j.selected) ++sel_count;
        if (j.kind == JunkKind::BrokenRegKey || j.kind == JunkKind::BrokenRegValue) ++reg_count;
        else ++file_count;
    }

    if (!is_scanning_junk_ && sel_count > 0) {
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, kDanger);
        char btn_lbl[48];
        std::snprintf(btn_lbl, sizeof(btn_lbl), "Clean Selected (%d)", sel_count);
        if (is_cleaning_items_) ImGui::BeginDisabled();
        if (ImGui::Button(is_cleaning_items_ ? "Cleaning..." : btn_lbl, ImVec2(sc(150.0f), sc(28.0f)))) {
            start_async_junk_cleanup();
        }
        if (is_cleaning_items_) ImGui::EndDisabled();
        ImGui::PopStyleColor();
    }

    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(kTextMuted, "Empty folders, dead shortcuts, broken App Paths, missing SharedDLLs & stale MuiCache (auto .reg backup).");

    if (!is_scanning_junk_ && !junk_items_.empty()) {
        ImGui::Spacing();
        auto sub_btn = [&](const char* lbl, int idx) {
            bool act = (junk_filter_subtab_ == idx);
            ImGui::PushStyleColor(ImGuiCol_Button, act ? acc : kBgControl);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, act ? accent_hover_color() : kBgControlHov);
            ImGui::PushStyleColor(ImGuiCol_Text, act ? kTextOnAccent : kTextMuted);
            if (ImGui::Button(lbl, ImVec2(0.0f, sc(24.0f)))) junk_filter_subtab_ = idx;
            ImGui::PopStyleColor(3);
        };
        char all_lbl[32], fl_lbl[36], rg_lbl[32];
        std::snprintf(all_lbl, sizeof(all_lbl), "All (%zu)", junk_items_.size());
        std::snprintf(fl_lbl, sizeof(fl_lbl), "Files & Links (%d)", file_count);
        std::snprintf(rg_lbl, sizeof(rg_lbl), "Registry (%d)", reg_count);
        sub_btn(all_lbl, 0);
        ImGui::SameLine(0.0f, sc(6.0f));
        sub_btn(fl_lbl, 1);
        ImGui::SameLine(0.0f, sc(6.0f));
        sub_btn(rg_lbl, 2);

        ImGui::SameLine(0.0f, sc(16.0f));
        if (ImGui::Button("Select All", ImVec2(sc(76.0f), sc(24.0f)))) {
            for (auto& j : junk_items_) j.selected = true;
        }
        ImGui::SameLine(0.0f, sc(4.0f));
        if (ImGui::Button("None", ImVec2(sc(58.0f), sc(24.0f)))) {
            for (auto& j : junk_items_) j.selected = false;
        }
    }

    ImGui::Spacing();

    if (is_scanning_junk_) {
        float target = junk_progress_.fraction.load();
        junk_bar_anim_ = exp_decay(junk_bar_anim_, target, 12.0f, dt);
        ImGui::ProgressBar(junk_bar_anim_, ImVec2(-1.0f, sc(18.0f)));
        ImGui::TextColored(kTextMuted, "Scanning folders, shortcuts & Windows registry... (%d found)", junk_progress_.found_count.load());
        if (ImGui::Button("Cancel Scan")) junk_progress_.cancel.store(true);
    } else {
        std::vector<int> vis;
        vis.reserve(junk_items_.size());
        for (int i = 0; i < static_cast<int>(junk_items_.size()); ++i) {
            const auto& item = junk_items_[i];
            bool is_reg = (item.kind == JunkKind::BrokenRegKey || item.kind == JunkKind::BrokenRegValue);
            if (junk_filter_subtab_ == 1 && is_reg) continue;
            if (junk_filter_subtab_ == 2 && !is_reg) continue;
            if (search_buf_[0] == '\0' || icontains(item.path, search_buf_) || icontains(item.detail, search_buf_)) {
                vis.push_back(i);
            }
        }
        if (vis.empty()) {
            ImGui::TextColored(kTextMuted, junk_items_.empty()
                ? "Click 'Scan Junk & Registry' to find empty folders, dead shortcuts, and safe broken registry entries."
                : "No junk or registry items match your filter.");
            ImGui::EndChild();
            return;
        }
        ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerH;
        if (ImGui::BeginTable("##JunkTable", 4, flags)) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("##Sel",  ImGuiTableColumnFlags_WidthFixed, sc(28.0f));
            ImGui::TableSetupColumn("Type",   ImGuiTableColumnFlags_WidthFixed, sc(98.0f));
            ImGui::TableSetupColumn("Path",   ImGuiTableColumnFlags_WidthStretch, 0.60f);
            ImGui::TableSetupColumn("Detail", ImGuiTableColumnFlags_WidthStretch, 0.40f);
            ImGui::TableHeadersRow();

            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(vis.size()));
            while (clipper.Step()) {
                for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; ++r) {
                    int idx = vis[r];
                    auto& item = junk_items_[idx];
                    ImGui::TableNextRow();
                    ImGui::PushID(idx);

                    ImGui::TableNextColumn();
                    ImGui::Checkbox("##jsel", &item.selected);

                    ImGui::TableNextColumn();
                    ImGui::AlignTextToFramePadding();
                    const char* tag = "[EMPTY DIR]";
                    ImVec4 tag_col = acc;
                    switch (item.kind) {
                        case JunkKind::EmptyDirectory: tag = "[EMPTY DIR]"; tag_col = acc;      break;
                        case JunkKind::DeadShortcut:   tag = "[DEAD LNK]";  tag_col = kWarning; break;
                        case JunkKind::BrokenRegKey:   tag = "[REG KEY]";   tag_col = kPurple;  break;
                        case JunkKind::BrokenRegValue: tag = "[REG VAL]";   tag_col = kCyan;    break;
                    }
                    ImGui::TextColored(tag_col, "%s", tag);

                    ImGui::TableNextColumn();
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextUnformatted(item.path.c_str());

                    ImGui::TableNextColumn();
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(kTextMuted, "%s", item.detail.c_str());

                    ImGui::PopID();
                }
            }
            ImGui::EndTable();
        }
    }
    ImGui::EndChild();
}

void AppUI::draw_history_view(float bottom_reserve) {
    float h = std::max(120.0f, ImGui::GetContentRegionAvail().y - bottom_reserve);
    ImGui::BeginChild("##HistoryPane", ImVec2(0.0f, h), ImGuiChildFlags_None);

    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(kTextPrimary, "Uninstall & Cleanup History (%zu entries)", history_.size());
    ImGui::SameLine();
    ImGui::TextColored(kTextMuted, "  Registry keys deleted during leftover cleanup are backed up automatically.");
    ImGui::Spacing();

    std::vector<int> vis;
    vis.reserve(history_.size());
    for (int i = 0; i < static_cast<int>(history_.size()); ++i) {
        if (search_buf_[0] == '\0' || icontains(history_[i].target, search_buf_) || icontains(history_[i].action, search_buf_)) {
            vis.push_back(i);
        }
    }
    if (vis.empty()) {
        ImGui::TextColored(kTextMuted, history_.empty() ? "No uninstall or cleanup actions logged yet." : "No history entries match your filter.");
        ImGui::EndChild();
        return;
    }

    ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerH;
    if (ImGui::BeginTable("##HistTable", 5, flags)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Time",   ImGuiTableColumnFlags_WidthFixed, sc(146.0f));
        ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthFixed, sc(128.0f));
        ImGui::TableSetupColumn("Target", ImGuiTableColumnFlags_WidthStretch, 0.60f);
        ImGui::TableSetupColumn("Freed",  ImGuiTableColumnFlags_WidthFixed, sc(92.0f));
        ImGui::TableSetupColumn("Undo",   ImGuiTableColumnFlags_WidthFixed, sc(102.0f));
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(vis.size()));
        while (clipper.Step()) {
            for (int r = clipper.DisplayStart; r < clipper.DisplayEnd; ++r) {
                int idx = vis[r];
                const auto& e = history_[idx];
                ImGui::TableNextRow();
                ImGui::PushID(idx);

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
                    if (ImGui::Button("Restore .reg", ImVec2(sc(92.0f), 0.0f))) {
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
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();
}

void AppUI::draw_status_bar() {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x;
    float sb_y = std::floor(p.y + 1.0f) + 0.5f;
    dl->AddLine(
        ImVec2(std::floor(p.x - 14.0f), sb_y),
        ImVec2(std::ceil(p.x + w + 14.0f), sb_y),
        color_to_u32(kDivider),
        1.0f
    );
    ImGui::Dummy(ImVec2(0.0f, sc(5.0f)));

    const float bar_y = ImGui::GetCursorScreenPos().y;
    const float bar_h = sc(24.0f);

    char left_buf[160]{};
    ImVec4 left_col = kTextMuted;
    if (is_refreshing_) {
        std::snprintf(left_buf, sizeof(left_buf), "Scanning installed apps & packages...");
        left_col = accent_color();

    } else if (is_cleaning_items_) {
        std::snprintf(left_buf, sizeof(left_buf), "Cleaning selected items...");
        left_col = kWarning;
    } else if (active_uninstall_proc_) {
        std::snprintf(left_buf, sizeof(left_buf), "Uninstaller running...");
        left_col = accent_color();
    } else if (size_scanner_.is_running()) {
        std::snprintf(left_buf, sizeof(left_buf), "%zu apps installed  -  %s  -  Sizing (%d/%d)...",
                      filtered_indices_.size(), format_size_kb(shown_size_kb_).c_str(),
                      size_scanner_.completed_count(), size_scanner_.total_count());
        left_col = accent_color();
    } else {
        std::snprintf(left_buf, sizeof(left_buf), "%zu apps installed  -  %s total disk space",
                      filtered_indices_.size(), format_size_kb(shown_size_kb_).c_str());
    }

    ImVec2 lsz = ImGui::CalcTextSize(left_buf);
    dl->AddText(ImVec2(p.x, std::floor(bar_y + (bar_h - lsz.y) * 0.5f)), color_to_u32(left_col), left_buf);

    // Right side: ShieldCheck + "Force Removal: Boundary-safe mode active (v1.3.5)" + "Analyze Residuals" button
    const char* btn_txt = "Analyze Residuals";
    const float btn_w = ImGui::CalcTextSize(btn_txt).x + sc(22.0f);
    char shield_txt[96];
    std::snprintf(shield_txt, sizeof(shield_txt), "Force Removal: Boundary-safe mode active");
    const float shield_w = sc(18.0f) + ImGui::CalcTextSize(shield_txt).x;
    const float right_total = shield_w + sc(12.0f) + btn_w;

    float win_w = ImGui::GetWindowWidth();
    float right_start = win_w - right_total - sc(14.0f);
    if (right_start > lsz.x + sc(34.0f)) {
        float sx = ImGui::GetWindowPos().x + right_start;
        draw_vec_icon(dl, VecIcon::ShieldCheck, ImVec2(sx + sc(6.0f), bar_y + bar_h * 0.5f), 5.8f * dpi_scale_, color_to_u32(kSuccess));
        ImVec2 st_sz = ImGui::CalcTextSize(shield_txt);
        dl->AddText(ImVec2(sx + sc(17.0f), std::floor(bar_y + (bar_h - st_sz.y) * 0.5f)), color_to_u32(kTextMuted), shield_txt);

        ImGui::SetCursorScreenPos(ImVec2(sx + shield_w + sc(12.0f), bar_y));
        if (ImGui::Button(btn_txt, ImVec2(btn_w, bar_h))) {
            InstalledApp* sel = nullptr;
            if (!selected_id_.empty()) {
                for (auto& a : apps_) {
                    if (a.id == selected_id_) { sel = &a; break; }
                }
            }
            if (sel && sel->hive != RegHive::StoreAppX) {
                start_leftover_scan(*sel, false);
            } else {
                workspace_ = WorkspaceTab::JunkSweep;
                start_junk_scan();
            }
        }
    } else {
        ImGui::Dummy(ImVec2(0.0f, bar_h));
    }
}

void AppUI::draw_proc_blocker_modal() {
    if (proc_blocker_open_) ImGui::OpenPopup("Running Processes Detected");

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(sc(540.0f), sc(300.0f)), ImGuiCond_Appearing);

    if (ImGui::BeginPopupModal("Running Processes Detected", &proc_blocker_open_, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse)) {
        if (!proc_blocker_open_) {
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
            return;
        }

        ImGui::TextWrapped("%s currently has %zu running process(es) inside its install folder. Closing them prevents locked-file errors.",
                           pending_action_app_.name.c_str(), blocking_procs_.size());
        ImGui::Spacing();

        ImGui::BeginChild("##ProcList", ImVec2(0.0f, -sc(46.0f)), ImGuiChildFlags_Borders);
        for (const auto& p : blocking_procs_) {
            ImGui::BulletText("%s  (PID %lu)", p.name.c_str(), static_cast<unsigned long>(p.pid));
        }
        ImGui::EndChild();

        ImGui::Spacing();
        if (is_killing_procs_) {
            ImGui::ProgressBar(-1.0f * static_cast<float>(ImGui::GetTime()), ImVec2(-1.0f, sc(24.0f)), "Terminating running processes...");
        } else {
            ImGui::PushStyleColor(ImGuiCol_Button, kDanger);
            if (ImGui::Button("Kill & Continue", ImVec2(sc(140.0f), sc(28.0f)))) {
                std::vector<DWORD> pids;
                pids.reserve(blocking_procs_.size());
                for (const auto& p : blocking_procs_) pids.push_back(p.pid);
                is_killing_procs_ = true;
                kill_future_ = std::async(std::launch::async, [pids = std::move(pids)]() {
                    return kill_processes(pids);
                });
            }
            ImGui::PopStyleColor();

            ImGui::SameLine();
            if (ImGui::Button("Continue Anyway", ImVec2(sc(138.0f), sc(28.0f)))) {
                proceed_pending_action();
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(sc(80.0f), sc(28.0f)))) {
                proc_blocker_open_ = false;
                pending_action_kind_ = PendingActionKind::None;
                blocking_procs_.clear();
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    }
}

void AppUI::draw_reboot_queue_modal() {
    if (reboot_modal_open_) ImGui::OpenPopup("Locked Files Detected");

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(sc(580.0f), sc(320.0f)), ImGuiCond_Appearing);

    if (ImGui::BeginPopupModal("Locked Files Detected", &reboot_modal_open_, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse)) {
        if (!reboot_modal_open_) {
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
            return;
        }

        ImGui::TextWrapped("%zu file(s) or folder(s) could not be deleted because they are locked by Windows. Queue them for deletion on next reboot?",
                           locked_delete_paths_.size());
        ImGui::Spacing();

        ImGui::BeginChild("##LockedList", ImVec2(0.0f, -sc(46.0f)), ImGuiChildFlags_Borders);
        for (const auto& p : locked_delete_paths_) {
            ImGui::BulletText("%s", p.c_str());
        }
        ImGui::EndChild();

        ImGui::Spacing();
        if (is_queuing_reboot_) {
            ImGui::ProgressBar(-1.0f * static_cast<float>(ImGui::GetTime()), ImVec2(-1.0f, sc(24.0f)), "Queuing locked paths for next reboot...");
        } else {
            ImGui::PushStyleColor(ImGuiCol_Button, kWarning);
            ImGui::PushStyleColor(ImGuiCol_Text, kTextOnAccent);
            if (ImGui::Button("Queue for Reboot (Admin)", ImVec2(sc(196.0f), sc(28.0f)))) {
                is_queuing_reboot_ = true;
                auto paths = locked_delete_paths_;
                reboot_future_ = std::async(std::launch::async, [paths = std::move(paths)]() {
                    return queue_delete_on_reboot(paths);
                });
            }
            ImGui::PopStyleColor(2);

            ImGui::SameLine();
            if (ImGui::Button("Skip", ImVec2(sc(80.0f), sc(28.0f)))) {
                locked_delete_paths_.clear();
                reboot_modal_open_ = false;
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    }
}

void AppUI::draw_leftover_modal(float dt) {
    if (leftover_modal_open_) ImGui::OpenPopup("Leftover Scan");

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(sc(760.0f), sc(500.0f)), ImGuiCond_Appearing);

    if (ImGui::BeginPopupModal("Leftover Scan", &leftover_modal_open_, ImGuiWindowFlags_NoCollapse)) {
        if (!leftover_modal_open_) {
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
            return;
        }
        ImGui::Text("Target: %s", scan_target_app_.name.c_str());
        ImGui::Spacing();

        if (is_scanning_leftovers_) {
            float target = scan_progress_.fraction.load();
            scan_bar_anim_ = exp_decay(scan_bar_anim_, target, 10.0f, dt);
            ImGui::ProgressBar(scan_bar_anim_, ImVec2(-1.0f, sc(20.0f)));
            ImGui::TextColored(kTextMuted, "Scanning files, registry, services & tasks... (%d hits)", scan_progress_.found_count.load());
            if (ImGui::Button("Cancel Scan")) scan_progress_.cancel.store(true);
        } else if (is_cleaning_items_ && clean_from_modal_) {
            ImGui::TextColored(accent_color(), "Removing selected leftovers and backing up registry keys...");
            ImGui::Spacing();
            ImGui::ProgressBar(-1.0f * static_cast<float>(ImGui::GetTime()), ImVec2(-1.0f, sc(18.0f)), "Cleaning...");
        } else {
            uint64_t selected_bytes = 0;
            int selected_count = 0;
            std::vector<int> visible_idx;
            visible_idx.reserve(leftovers_.size());

            for (int i = 0; i < static_cast<int>(leftovers_.size()); ++i) {
                const auto& item = leftovers_[i];
                if (item.selected) {
                    ++selected_count;
                    selected_bytes += item.size_bytes;
                }
                if (leftover_filter_buf_[0] == '\0' ||
                    icontains(item.path, leftover_filter_buf_) ||
                    icontains(item.detail, leftover_filter_buf_)) {
                    visible_idx.push_back(i);
                }
            }

            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(kTextMuted, "Found %zu items (%d selected, %s)",
                               leftovers_.size(), selected_count, format_size_bytes(selected_bytes).c_str());

            if (!leftovers_.empty()) {
                ImGui::SameLine(std::max(sc(280.0f), ImGui::GetWindowWidth() - sc(258.0f)));
                if (ImGui::Button("High Only", ImVec2(sc(80.0f), 0.0f))) {
                    for (auto& item : leftovers_) item.selected = (item.confidence == LeftoverConfidence::High);
                }
                ImGui::SameLine(0.0f, 4.0f);
                if (ImGui::Button("Select All", ImVec2(sc(80.0f), 0.0f))) {
                    for (int idx : visible_idx) leftovers_[idx].selected = true;
                }
                ImGui::SameLine(0.0f, 4.0f);
                if (ImGui::Button("None", ImVec2(sc(66.0f), 0.0f))) {
                    for (int idx : visible_idx) leftovers_[idx].selected = false;
                }

                ImGui::SetNextItemWidth(-1.0f);
                ImGui::InputTextWithHint("##LeftoverFilter", "Filter detected leftovers...", leftover_filter_buf_, sizeof(leftover_filter_buf_));
            }

            ImGui::BeginChild("##LeftoverList", ImVec2(0.0f, -sc(66.0f)), ImGuiChildFlags_Borders);
            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(visible_idx.size()));
            while (clipper.Step()) {
                for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                    int idx = visible_idx[row];
                    auto& item = leftovers_[idx];
                    ImGui::PushID(idx);
                    ImGui::Checkbox("##sel", &item.selected);
                    ImGui::SameLine();

                    const char* conf_lbl = "MED";
                    ImVec4 conf_col = kWarning;
                    if (item.confidence == LeftoverConfidence::High) { conf_lbl = "HIGH"; conf_col = kSuccess; }
                    else if (item.confidence == LeftoverConfidence::Low) { conf_lbl = "LOW"; conf_col = kDanger; }

                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(conf_col, "[%s]", conf_lbl);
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

                    ImGui::TextColored(tag_col, "%s", tag);
                    ImGui::SameLine();
                    ImGui::TextUnformatted(item.path.c_str());
                    if (item.size_bytes > 0) {
                        ImGui::SameLine();
                        ImGui::TextColored(kTextMuted, "(%s)", format_size_bytes(item.size_bytes).c_str());
                    }
                    ImGui::PopID();
                }
            }
            if (leftovers_.empty()) {
                ImGui::TextColored(kSuccess, "Clean. No leftover files, registry keys, services, or tasks detected.");
            } else if (visible_idx.empty()) {
                ImGui::TextColored(kTextMuted, "No leftovers match the current filter.");
            }
            ImGui::EndChild();

            ImGui::Spacing();
            if (ImGui::Checkbox("Move files to Recycle Bin (safer)", &settings_.use_recycle_bin)) persist_settings();

            if (selected_count > 0) {
                ImGui::PushStyleColor(ImGuiCol_Button, kDanger);
                if (ImGui::Button("Remove Selected")) {
                    start_async_cleanup(leftovers_, "Leftover Clean", scan_target_app_.name, true);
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
    if (settings_modal_open_) ImGui::OpenPopup("UninstallBai Settings");

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(sc(510.0f), sc(488.0f)), ImGuiCond_Appearing);

    if (ImGui::BeginPopupModal("UninstallBai Settings", &settings_modal_open_, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImGui::TextColored(kTextMuted, "Portable settings are saved to uninstallbai.ini next to UninstallBai.exe.");
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        bool changed = false;
        if (ImGui::Checkbox("Compact row density", &settings_.compact_density)) changed = true;
        if (ImGui::Checkbox("Move deleted leftovers to Recycle Bin by default", &settings_.use_recycle_bin)) changed = true;
        if (ImGui::Checkbox("Quiet batch uninstall (auto-apply silent flags)", &settings_.quiet_batch)) changed = true;
        if (ImGui::Checkbox("Double-click row launches Uninstall (unchecked = Details)", &settings_.double_click_uninstall)) changed = true;

        ImGui::Spacing();
        ImGui::TextColored(kTextPrimary, "Accent Color");
        for (int i = 0; i < 5; ++i) {
            if (i > 0) ImGui::SameLine();
            bool active = (settings_.accent_preset == i);
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(kAccentPresets[i].x, kAccentPresets[i].y, kAccentPresets[i].z, active ? 0.90f : 0.25f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kAccentPresets[i]);
            if (ImGui::Button(kAccentNames[i], ImVec2(sc(82.0f), sc(25.0f)))) {
                settings_.accent_preset = i;
                changed = true;
            }
            ImGui::PopStyleColor(2);
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::TextColored(kTextPrimary, "Custom Portable App Folders");
        ImGui::SetNextItemWidth(sc(312.0f));
        ImGui::InputTextWithHint("##CustomDir", "Example: D:\\MyPortableApps", custom_dir_buf_, sizeof(custom_dir_buf_));
        ImGui::SameLine();
        if (ImGui::Button("Browse", ImVec2(sc(74.0f), 0.0f))) {
            std::string picked = browse_for_folder(hwnd_, L"Select Portable Apps Folder");
            if (!picked.empty()) {
                std::snprintf(custom_dir_buf_, sizeof(custom_dir_buf_), "%s", picked.c_str());
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Add", ImVec2(sc(58.0f), 0.0f)) && custom_dir_buf_[0] != '\0') {
            std::string dir(custom_dir_buf_);
            if (std::find(settings_.custom_portable_dirs.begin(), settings_.custom_portable_dirs.end(), dir) == settings_.custom_portable_dirs.end()) {
                settings_.custom_portable_dirs.push_back(dir);
                custom_dir_buf_[0] = '\0';
                changed = true;
                refresh_apps_async();
            }
        }

        ImGui::BeginChild("##PortDirs", ImVec2(0.0f, sc(84.0f)), ImGuiChildFlags_Borders);
        int remove_dir = -1;
        for (size_t i = 0; i < settings_.custom_portable_dirs.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::Button("x", ImVec2(sc(22.0f), 0.0f))) remove_dir = static_cast<int>(i);
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(settings_.custom_portable_dirs[i].c_str());
            ImGui::PopID();
        }
        if (settings_.custom_portable_dirs.empty()) {
            ImGui::TextColored(kTextDim, "Defaults already scanned: C:\\Tools, C:\\Portable, D:\\Tools, AppData\\Local\\Programs");
        }
        ImGui::EndChild();

        if (remove_dir >= 0) {
            settings_.custom_portable_dirs.erase(settings_.custom_portable_dirs.begin() + remove_dir);
            changed = true;
            refresh_apps_async();
        }

        if (changed) {
            apply_theme(dpi_scale_);
            persist_settings();
        }

        ImGui::Spacing();
        if (ImGui::Button("Clear Icon & Size Cache", ImVec2(sc(176.0f), sc(28.0f)))) {
            size_scanner_.stop();
            clear_disk_caches();
            if (icons_) icons_->clear_entries();
            refresh_apps_async();
            push_toast("Cleared icon & size disk caches. Rescanning...", kSuccess);
        }
        ImGui::SameLine();
        if (ImGui::Button("Close", ImVec2(sc(90.0f), sc(28.0f)))) {
            settings_modal_open_ = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void AppUI::draw_about_modal() {
    if (about_modal_open_) ImGui::OpenPopup("About UninstallBai");

    const ImVec4 acc = accent_color();
    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(sc(550.0f), sc(456.0f)), ImGuiCond_Appearing);

    ImGuiWindowFlags modal_flags =
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse;

    if (ImGui::BeginPopupModal("About UninstallBai", &about_modal_open_, modal_flags)) {
        // Top hero header card (no scrollbar, clean vertical alignment)
        const float hero_h = sc(94.0f);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, kBgCard);
        ImGui::PushStyleColor(ImGuiCol_Border, kBorderSoft);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 7.0f);
        ImGui::BeginChild(
            "##AboutHero",
            ImVec2(0.0f, hero_h),
            ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding,
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse
        );
        {
            const float icon_sz = sc(56.0f);
            ImVec2 avail_hero = ImGui::GetContentRegionAvail();
            ImVec2 emb_pos = ImGui::GetCursorScreenPos();
            emb_pos.y = std::floor(emb_pos.y + std::max(0.0f, (avail_hero.y - icon_sz) * 0.5f));
            ImTextureID brand_tex = icons_ ? icons_->brand_icon() : static_cast<ImTextureID>(0);
            if (brand_tex != static_cast<ImTextureID>(0)) {
                ImGui::GetWindowDrawList()->AddImage(brand_tex, emb_pos, ImVec2(emb_pos.x + icon_sz, emb_pos.y + icon_sz));
            } else {
                draw_app_emblem(ImGui::GetWindowDrawList(), emb_pos, icon_sz, acc);
            }
            ImGui::Dummy(ImVec2(icon_sz, avail_hero.y));

            ImGui::SameLine(0.0f, sc(14.0f));
            ImGui::BeginGroup();
            if (font_title_) ImGui::PushFont(font_title_);
            ImGui::TextColored(kTextPrimary, "UninstallBai");
            if (font_title_) ImGui::PopFont();

            ImDrawList* hdl = ImGui::GetWindowDrawList();
            char ver_txt[32];
            std::snprintf(ver_txt, sizeof(ver_txt), "v%s", kAppVersion);
            ImVec2 vp0 = ImGui::GetCursorScreenPos();
            ImVec2 vsz = calc_badge_size(ver_txt);
            draw_pill_badge_at(hdl, vp0, ver_txt, acc);
            ImVec2 ap0(vp0.x + vsz.x + sc(6.0f), vp0.y);
            ImVec2 asz = calc_badge_size("Windows x64 Native");
            draw_pill_badge_at(hdl, ap0, "Windows x64 Native", kTextMuted);
            ImGui::Dummy(ImVec2(vsz.x + asz.x + sc(6.0f), vsz.y + sc(2.0f)));

            ImGui::TextColored(kTextMuted, "Built by leebayouk  -  C++20 / Win32 / Direct3D 11");
            ImGui::EndGroup();
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);

        ImGui::Spacing();
        ImGui::TextWrapped(
            "Fast, portable Windows uninstaller and cleanup suite. Detects apps across major "
            "storefronts, removes leftovers with boundary-safe protection and automatic .reg "
            "backups, and keeps your system clean with zero runtime bloat."
        );
        ImGui::Spacing();

        // Compact 2x2 feature highlight cards (child windows handle clipping & wrapping cleanly with zero scrollbars)
        struct FeatCard { const char* id; VecIcon icon; ImVec4 col; const char* title; const char* desc; };
        const FeatCard cards[4] = {
            { "##AboutCard0", VecIcon::Grid,        acc,      "Multi-Storefront Engine", "Win32, Store, Steam, Epic, GOG, Riot, Xbox, Scoop & Choco" },
            { "##AboutCard1", VecIcon::ShieldCheck, kSuccess, "Boundary-Safe Force",     "Cross-app protected deep scan, Reboot Delete & .reg Undo" },
            { "##AboutCard2", VecIcon::Broom,       kWarning, "Junk & Registry Cleaner", "Empty folders, dead shortcuts, App Paths, DLLs & MuiCache" },
            { "##AboutCard3", VecIcon::Sliders,     kPurple,  "Live Tracer & Features",  "Real-time install watcher, Startup, Extensions & DISM" }
        };

        const float gap = sc(8.0f);
        const float card_w = std::floor((ImGui::GetContentRegionAvail().x - gap) * 0.5f);
        const float card_h = sc(82.0f);

        ImGui::PushStyleColor(ImGuiCol_ChildBg, kBgCard);
        ImGui::PushStyleColor(ImGuiCol_Border, kBorderSoft);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 7.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(sc(11.0f), sc(9.0f)));
        for (int i = 0; i < 4; ++i) {
            if (i % 2 == 1) ImGui::SameLine(0.0f, gap);
            ImGui::BeginChild(
                cards[i].id,
                ImVec2(card_w, card_h),
                ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding,
                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse
            );
            {
                ImDrawList* cdl = ImGui::GetWindowDrawList();
                ImVec2 ic_pos = ImGui::GetCursorScreenPos();
                if (font_bold_) ImGui::PushFont(font_bold_);
                float title_h = ImGui::GetTextLineHeight();
                draw_vec_icon(cdl, cards[i].icon, ImVec2(ic_pos.x + sc(6.0f), ic_pos.y + title_h * 0.5f), 5.6f * dpi_scale_, color_to_u32(cards[i].col));
                ImGui::Dummy(ImVec2(sc(16.0f), title_h));
                ImGui::SameLine(0.0f, sc(4.0f));
                ImGui::TextColored(kTextPrimary, "%s", cards[i].title);
                if (font_bold_) ImGui::PopFont();

                ImGui::PushStyleColor(ImGuiCol_Text, kTextMuted);
                ImGui::TextWrapped("%s", cards[i].desc);
                ImGui::PopStyleColor();
            }
            ImGui::EndChild();
            if (i == 1) ImGui::Dummy(ImVec2(0.0f, sc(2.0f)));
        }
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(2);

        ImGui::Spacing();
        ImGui::TextColored(kTextDim, "CLI: UninstallBai.exe --list --json  |  --export apps.json");
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        std::string repo_url = "https://github.com/" + std::string(kGithubRepo);
        std::string rel_url = repo_url + "/releases";

        ImGui::PushStyleColor(ImGuiCol_Button, acc);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, accent_hover_color());
        ImGui::PushStyleColor(ImGuiCol_Text, kTextOnAccent);
        if (ImGui::Button("GitHub Repo", ImVec2(sc(114.0f), sc(28.0f)))) open_url(repo_url);
        ImGui::PopStyleColor(3);

        ImGui::SameLine();
        if (ImGui::Button("Releases", ImVec2(sc(90.0f), sc(28.0f)))) open_url(rel_url);

        ImGui::SameLine();
        if (is_checking_updates_) ImGui::BeginDisabled();
        if (ImGui::Button(is_checking_updates_ ? "Checking..." : "Check Updates", ImVec2(sc(126.0f), sc(28.0f)))) {
            check_updates_async(true);
        }
        if (is_checking_updates_) ImGui::EndDisabled();

        float close_x = ImGui::GetWindowWidth() - sc(98.0f);
        if (close_x > sc(360.0f)) ImGui::SameLine(close_x);
        if (ImGui::Button("Close", ImVec2(sc(84.0f), sc(28.0f)))) {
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
    float y = vp->Pos.y + vp->Size.y - sc(38.0f);
    const float max_toast_w = std::max(sc(220.0f), vp->Size.x * 0.55f);

    for (int i = static_cast<int>(toasts_.size()) - 1; i >= 0; --i) {
        Toast& t = toasts_[i];
        t.age += dt;
        float target = (t.age < t.lifetime - 0.35f) ? 1.0f : 0.0f;
        t.anim.step(target, 300.0f, 26.0f, dt);

        float a = std::clamp(t.anim.value, 0.0f, 1.0f);
        ImVec2 text_sz = ImGui::CalcTextSize(t.message.c_str());
        float pad_x = sc(14.0f);
        float pad_y = sc(8.0f);
        float box_w = std::min(max_toast_w, text_sz.x + pad_x * 2.0f + sc(8.0f));
        float box_h = text_sz.y + pad_y * 2.0f;

        float x = vp->Pos.x + vp->Size.x - sc(16.0f) - box_w + (1.0f - t.anim.value) * sc(38.0f);
        y -= box_h;

        ImVec4 bg = kBgControl;
        bg.w = 0.96f * a;
        ImVec4 border = t.accent;
        border.w = 0.85f * a;
        ImVec4 txt = kTextPrimary;
        txt.w = a;

        dl->AddRectFilled(ImVec2(x, y), ImVec2(x + box_w, y + box_h), color_to_u32(bg), 6.0f);
        dl->AddRectFilled(ImVec2(x, y), ImVec2(x + sc(3.5f), y + box_h), color_to_u32(border), 6.0f);
        dl->AddRect(ImVec2(x, y), ImVec2(x + box_w, y + box_h), color_to_u32(ImVec4(kBorder.x, kBorder.y, kBorder.z, 0.6f * a)), 6.0f);
        draw_clipped_text(dl, x + pad_x + sc(4.0f), y + pad_y, box_w - pad_x * 2.0f - sc(4.0f), color_to_u32(txt), t.message);

        y -= sc(6.0f);
    }

    toasts_.erase(
        std::remove_if(toasts_.begin(), toasts_.end(), [](const Toast& t) {
            return t.age >= t.lifetime && t.anim.value < 0.02f;
        }),
        toasts_.end()
    );
}

} // namespace ub
