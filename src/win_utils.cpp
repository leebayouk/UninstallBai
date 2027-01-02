#include "win_utils.hpp"

#include <ShlObj.h>
#include <ShObjIdl.h>
#include <shellapi.h>
#include <filesystem>

namespace ub {

std::string wide_to_utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

std::wstring expand_env_w(const std::wstring& s) {
    if (s.find(L'%') == std::wstring::npos) return s;
    DWORD needed = ExpandEnvironmentStringsW(s.c_str(), nullptr, 0);
    if (needed > 1) {
        std::wstring expanded(needed, L'\0');
        if (ExpandEnvironmentStringsW(s.c_str(), expanded.data(), needed) > 0) {
            while (!expanded.empty() && expanded.back() == L'\0') expanded.pop_back();
            return expanded;
        }
    }
    return s;
}

std::wstring get_known_folder_w(REFKNOWNFOLDERID id) {
    PWSTR raw = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &raw)) && raw) {
        std::wstring result(raw);
        CoTaskMemFree(raw);
        return result;
    }
    return {};
}

std::wstring get_self_exe_path() {
    std::wstring buf(MAX_PATH, L'\0');
    while (buf.size() <= 32768) {
        DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (n == 0) return {};
        if (n < buf.size() - 1) {
            buf.resize(n);
            return buf;
        }
        buf.resize(buf.size() * 2);
    }
    return {};
}

bool delete_path_shell(std::wstring path, bool recycle) {
    while (path.size() > 3 && (path.back() == L'\\' || path.back() == L'/')) {
        path.pop_back();
    }
    for (wchar_t& c : path) {
        if (c == L'/') c = L'\\';
    }
    if (path.empty()) return false;

    // Treat already-removed paths as success for both Recycle Bin and permanent deletes
    std::error_code ec;
    std::filesystem::path p(path);
    if (!std::filesystem::exists(p, ec)) return true;

    // Permanent deletes bypass Shell/COM completely so worker threads never hang on Shell proxies
    if (!recycle) {
        DWORD attr = GetFileAttributesW(path.c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_READONLY)) {
            SetFileAttributesW(path.c_str(), attr & ~FILE_ATTRIBUTE_READONLY);
        }
        std::filesystem::remove_all(p, ec);
        if (!ec && !std::filesystem::exists(p, ec)) return true;

        // Retry once after stripping read-only attributes inside the directory tree
        if (std::filesystem::is_directory(p, ec)) {
            int cleared = 0;
            std::filesystem::recursive_directory_iterator it(p, std::filesystem::directory_options::skip_permission_denied, ec);
            std::filesystem::recursive_directory_iterator end;
            for (; !ec && it != end && cleared < 10000; it.increment(ec)) {
                DWORD ea = GetFileAttributesW(it->path().c_str());
                if (ea != INVALID_FILE_ATTRIBUTES && (ea & FILE_ATTRIBUTE_REPARSE_POINT)) {
                    it.disable_recursion_pending();
                    continue;
                }
                if (ea != INVALID_FILE_ATTRIBUTES && (ea & FILE_ATTRIBUTE_READONLY)) {
                    SetFileAttributesW(it->path().c_str(), ea & ~FILE_ATTRIBUTE_READONLY);
                    ++cleared;
                }
            }
            ec.clear();
            std::filesystem::remove_all(p, ec);
            if (!ec && !std::filesystem::exists(p, ec)) return true;
        }
    }

    // Ensure STA COM is initialized on worker threads before calling SHFileOperationW
    HRESULT com_hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool com_init = SUCCEEDED(com_hr);

    std::wstring double_null = path;
    double_null.push_back(L'\0');

    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = double_null.c_str();
    op.fFlags = FOF_NO_UI;
    if (recycle) {
        op.fFlags |= FOF_ALLOWUNDO;
    }
    int res = SHFileOperationW(&op);

    if (com_init) CoUninitialize();
    if (res == 0 && !op.fAnyOperationsAborted) return true;
    return !std::filesystem::exists(p, ec);
}

bool get_normal_window_rect(HWND hwnd, int& out_x, int& out_y, int& out_w, int& out_h) {
    if (!hwnd) return false;
    WINDOWPLACEMENT wp{};
    wp.length = sizeof(wp);
    if (!GetWindowPlacement(hwnd, &wp)) return false;
    int w = wp.rcNormalPosition.right - wp.rcNormalPosition.left;
    int h = wp.rcNormalPosition.bottom - wp.rcNormalPosition.top;
    if (w < 840 || h < 500) return false;
    out_x = wp.rcNormalPosition.left;
    out_y = wp.rcNormalPosition.top;
    out_w = w;
    out_h = h;
    return true;
}

bool get_normal_window_size(HWND hwnd, int& out_w, int& out_h) {
    int x = 0, y = 0;
    return get_normal_window_rect(hwnd, x, y, out_w, out_h);
}

std::string browse_for_folder(HWND owner, const wchar_t* title) {
    std::string result;
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))) || !dlg) {
        return result;
    }

    DWORD opts = 0;
    if (SUCCEEDED(dlg->GetOptions(&opts))) {
        dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    }
    if (title && title[0] != L'\0') {
        dlg->SetTitle(title);
    }

    if (SUCCEEDED(dlg->Show(owner))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item)) && item) {
            PWSTR raw_path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &raw_path)) && raw_path) {
                result = wide_to_utf8(raw_path);
                CoTaskMemFree(raw_path);
            }
            item->Release();
        }
    }
    dlg->Release();
    return result;
}

} // namespace ub
