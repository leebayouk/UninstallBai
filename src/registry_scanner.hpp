#pragma once

#include "logic.hpp"
#include "types.hpp"
#include "win_utils.hpp"
#include <string>
#include <vector>

namespace ub {

std::vector<InstalledApp> scan_installed_apps(const std::vector<std::string>& custom_portable_dirs = {});

bool launch_uninstaller(const InstalledApp& app, bool quiet, HANDLE* out_process = nullptr);
bool open_install_folder(const InstalledApp& app);
bool open_in_regedit(const std::string& full_reg_path);
bool search_app_online(const InstalledApp& app);
bool open_url(const std::string& url);
bool export_apps_csv(const std::vector<InstalledApp>& apps, std::string& out_path);
bool export_apps_csv_to_path(const std::vector<InstalledApp>& apps, const std::string& path_utf8);
std::string format_apps_json(const std::vector<InstalledApp>& apps);
bool export_apps_json(const std::vector<InstalledApp>& apps, const std::string& path_utf8);
bool export_apps_json_desktop(const std::vector<InstalledApp>& apps, std::string& out_path);

} // namespace ub
