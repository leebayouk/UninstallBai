#pragma once

#include "types.hpp"
#include <string>
#include <vector>

namespace sb {

std::string wide_to_utf8(const std::wstring& w);
std::wstring utf8_to_wide(const std::string& s);

std::vector<InstalledApp> scan_installed_apps();

bool launch_uninstaller(const InstalledApp& app, bool quiet, HANDLE* out_process = nullptr);
bool open_install_folder(const InstalledApp& app);
bool open_in_regedit(const std::string& full_reg_path);
bool search_app_online(const InstalledApp& app);
bool open_url(const std::string& url);
bool export_apps_csv(const std::vector<InstalledApp>& apps, std::string& out_path);

std::string format_size_bytes(uint64_t bytes);
std::string format_size_kb(uint64_t kb);
std::string format_install_date(const std::string& yyyymmdd);

} // namespace sb
