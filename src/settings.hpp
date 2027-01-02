#pragma once

#include "types.hpp"

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ub {

struct AppSettings {
    bool has_window_pos = false;
    int window_x = 0;
    int window_y = 0;
    int window_w = 1140;
    int window_h = 720;
    int drawer_w = 395;
    int sort_col = 0;
    bool sort_asc = true;
    bool compact_density = true;
    bool use_recycle_bin = true;
    bool quiet_batch = true;
    bool double_click_uninstall = false;
    int accent_preset = 0; // 0=Blue, 1=Emerald, 2=Violet, 3=Amber, 4=Rose
    std::unordered_set<std::string> protected_ids;
    std::unordered_map<std::string, std::string> app_notes;
    std::vector<std::string> custom_portable_dirs;
};

std::wstring get_app_dir();
AppSettings load_settings();
bool save_settings(const AppSettings& s);

std::vector<HistoryEntry> load_history();
void append_history(const std::string& action, const std::string& target, uint64_t freed_bytes, const std::string& backup_path = {});
std::string backup_registry_key_to_file(const std::string& reg_full_path, const std::string& label, bool is_wow32 = false);
bool restore_registry_backup(const std::string& reg_file_path);
void clear_disk_caches();

} // namespace ub
