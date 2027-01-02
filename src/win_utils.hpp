#pragma once

#include <Windows.h>
#include <ShlObj.h>
#include <string>

namespace ub {

std::string wide_to_utf8(const std::wstring& w);
std::wstring utf8_to_wide(const std::string& s);
std::wstring expand_env_w(const std::wstring& s);
std::wstring get_known_folder_w(REFKNOWNFOLDERID id);
std::wstring get_self_exe_path();
bool delete_path_shell(std::wstring path, bool recycle);
bool get_normal_window_size(HWND hwnd, int& out_w, int& out_h);
bool get_normal_window_rect(HWND hwnd, int& out_x, int& out_y, int& out_w, int& out_h);
std::string browse_for_folder(HWND owner, const wchar_t* title);

} // namespace ub
