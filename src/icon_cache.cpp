#include "icon_cache.hpp"
#include "logic.hpp"
#include "settings.hpp"
#include "win_utils.hpp"
#include "resource.hpp"

#include <shellapi.h>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <vector>

namespace ub {

namespace {

using Microsoft::WRL::ComPtr;

bool parse_icon_spec(const std::string& raw_utf8, std::wstring& out_path, int& out_index) {
    out_path.clear();
    out_index = 0;
    if (raw_utf8.empty()) return false;

    std::wstring s = expand_env_w(utf8_to_wide(raw_utf8));
    while (!s.empty() && s.front() == L' ') s.erase(s.begin());
    while (!s.empty() && s.back() == L' ') s.pop_back();
    if (s.empty()) return false;

    size_t comma = s.rfind(L',');
    if (comma != std::wstring::npos) {
        std::wstring idx_str = s.substr(comma + 1);
        while (!idx_str.empty() && idx_str.front() == L' ') idx_str.erase(idx_str.begin());
        if (!idx_str.empty() && (idx_str.front() == L'-' || iswdigit(idx_str.front()))) {
            out_index = _wtoi(idx_str.c_str());
            s = s.substr(0, comma);
        }
    }

    while (!s.empty() && (s.front() == L'"' || s.front() == L' ')) s.erase(s.begin());
    while (!s.empty() && (s.back() == L'"' || s.back() == L' ')) s.pop_back();
    if (s.empty()) return false;

    out_path = s;
    return true;
}

std::wstring extract_exe_from_cmd(const std::string& cmd_utf8) {
    if (cmd_utf8.empty()) return {};
    std::wstring cmd = expand_env_w(utf8_to_wide(cmd_utf8));
    std::wstring path;
    if (!cmd.empty() && cmd.front() == L'"') {
        size_t q = cmd.find(L'"', 1);
        if (q != std::wstring::npos) path = cmd.substr(1, q - 1);
    } else {
        std::wstring lower = cmd;
        for (wchar_t& c : lower) c = static_cast<wchar_t>(towlower(c));
        size_t exe = lower.find(L".exe");
        if (exe != std::wstring::npos) path = cmd.substr(0, exe + 4);
    }

    std::wstring lower = path;
    for (wchar_t& c : lower) c = static_cast<wchar_t>(towlower(c));
    if (lower.find(L"msiexec.exe") != std::wstring::npos ||
        lower.find(L"cmd.exe") != std::wstring::npos ||
        lower.find(L"powershell.exe") != std::wstring::npos ||
        lower.find(L"rundll32.exe") != std::wstring::npos) {
        return {};
    }
    return path;
}

} // namespace

void IconCache::init(ID3D11Device* device, HINSTANCE instance) {
    device_ = device;
    if (!device_) return;

    disk_cache_dir_ = get_app_dir() + L"\\uninstallbai_icon_cache";
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(disk_cache_dir_), ec);

    HICON h_brand = static_cast<HICON>(LoadImageW(
        instance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 64, 64, LR_DEFAULTCOLOR
    ));
    if (h_brand) {
        brand_srv_ = create_srv_from_hicon(h_brand);
        DestroyIcon(h_brand);
    }

    SHFILEINFOW sfi{};
    if (SHGetFileInfoW(L".exe", FILE_ATTRIBUTE_NORMAL, &sfi, sizeof(sfi),
                       SHGFI_ICON | SHGFI_USEFILEATTRIBUTES | SHGFI_LARGEICON) && sfi.hIcon) {
        default_srv_ = create_srv_from_hicon(sfi.hIcon);
        DestroyIcon(sfi.hIcon);
    }
}

void IconCache::shutdown() {
    cache_.clear();
    brand_srv_.Reset();
    default_srv_.Reset();
    device_ = nullptr;
}

void IconCache::clear_entries() {
    cache_.clear();
}

void IconCache::begin_frame() {
    loads_this_frame_ = 0;
    pending_loads_ = false;
}

ImTextureID IconCache::brand_icon() const {
    return brand_srv_ ? static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(brand_srv_.Get())) : static_cast<ImTextureID>(0);
}

ImTextureID IconCache::get_app_icon(const InstalledApp& app) {
    auto it = cache_.find(app.id);
    if (it != cache_.end()) {
        ID3D11ShaderResourceView* srv = it->second ? it->second.Get() : default_srv_.Get();
        return srv ? static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(srv)) : static_cast<ImTextureID>(0);
    }

    // Budget per-frame icon extractions so scrolling stays locked at 60fps
    constexpr int kMaxLoadsPerFrame = 6;
    if (loads_this_frame_ >= kMaxLoadsPerFrame) {
        pending_loads_ = true;
        return default_srv_ ? static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(default_srv_.Get())) : static_cast<ImTextureID>(0);
    }
    ++loads_this_frame_;

    ComPtr<ID3D11ShaderResourceView> srv;
    std::wstring cache_file;
    if (!disk_cache_dir_.empty()) {
        cache_file = disk_cache_dir_ + L"\\" + utf8_to_wide(fnv1a_64_hex(app.id)) + L".bgra";
        srv = load_srv_from_disk_cache(cache_file);
    }
    if (!srv) {
        HICON hicon = extract_hicon_for_app(app);
        if (hicon) {
            srv = create_srv_from_hicon(hicon, cache_file.empty() ? nullptr : &cache_file);
            DestroyIcon(hicon);
        }
    }

    cache_[app.id] = srv;
    ID3D11ShaderResourceView* out = srv ? srv.Get() : default_srv_.Get();
    return out ? static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(out)) : static_cast<ImTextureID>(0);
}

HICON IconCache::extract_hicon_for_app(const InstalledApp& app) {
    std::wstring icon_path;
    int icon_idx = 0;
    if (parse_icon_spec(app.display_icon, icon_path, icon_idx)) {
        DWORD attr = GetFileAttributesW(icon_path.c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
            HICON h_large = nullptr;
            HICON h_small = nullptr;
            if (ExtractIconExW(icon_path.c_str(), icon_idx, &h_large, &h_small, 1) > 0) {
                if (h_large) {
                    if (h_small) DestroyIcon(h_small);
                    return h_large;
                }
                if (h_small) return h_small;
            }
            SHFILEINFOW sfi{};
            if (SHGetFileInfoW(icon_path.c_str(), 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_LARGEICON) && sfi.hIcon) {
                return sfi.hIcon;
            }
        }
    }

    std::wstring exe = extract_exe_from_cmd(app.uninstall_string);
    if (!exe.empty()) {
        DWORD attr = GetFileAttributesW(exe.c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
            SHFILEINFOW sfi{};
            if (SHGetFileInfoW(exe.c_str(), 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_LARGEICON) && sfi.hIcon) {
                return sfi.hIcon;
            }
        }
    }

    return nullptr;
}

ComPtr<ID3D11ShaderResourceView> IconCache::create_srv_from_bgra(const uint8_t* pixels, int w, int h) {
    if (!device_ || !pixels || w <= 0 || h <= 0 || w > 256 || h > 256) return nullptr;

    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(w);
    td.Height = static_cast<UINT>(h);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA init{};
    init.pSysMem = pixels;
    init.SysMemPitch = static_cast<UINT>(w * 4);

    ComPtr<ID3D11Texture2D> tex;
    if (FAILED(device_->CreateTexture2D(&td, &init, &tex))) return nullptr;

    D3D11_SHADER_RESOURCE_VIEW_DESC srv_desc{};
    srv_desc.Format = td.Format;
    srv_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srv_desc.Texture2D.MipLevels = 1;

    ComPtr<ID3D11ShaderResourceView> srv;
    if (FAILED(device_->CreateShaderResourceView(tex.Get(), &srv_desc, &srv))) return nullptr;
    return srv;
}

ComPtr<ID3D11ShaderResourceView> IconCache::load_srv_from_disk_cache(const std::wstring& path) {
    std::ifstream ifs{ std::filesystem::path(path), std::ios::binary };
    if (!ifs.is_open()) return nullptr;

    uint32_t hdr[3]{};
    ifs.read(reinterpret_cast<char*>(hdr), sizeof(hdr));
    if (!ifs.good() || hdr[0] != 0x55424943u) return nullptr;
    int w = static_cast<int>(hdr[1]);
    int h = static_cast<int>(hdr[2]);
    if (w <= 0 || h <= 0 || w > 256 || h > 256) return nullptr;

    std::vector<uint8_t> pixels(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
    ifs.read(reinterpret_cast<char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
    if (!ifs.good()) return nullptr;
    return create_srv_from_bgra(pixels.data(), w, h);
}

ComPtr<ID3D11ShaderResourceView> IconCache::create_srv_from_hicon(HICON hicon, const std::wstring* save_cache_path) {
    if (!device_ || !hicon) return nullptr;

    ICONINFO ii{};
    if (!GetIconInfo(hicon, &ii)) return nullptr;

    auto cleanup_bitmaps = [&]() {
        if (ii.hbmColor) DeleteObject(ii.hbmColor);
        if (ii.hbmMask)  DeleteObject(ii.hbmMask);
    };

    if (!ii.hbmColor) {
        cleanup_bitmaps();
        return nullptr;
    }

    BITMAP bm{};
    if (GetObjectW(ii.hbmColor, sizeof(bm), &bm) == 0 || bm.bmWidth <= 0 || bm.bmHeight <= 0 ||
        bm.bmWidth > 256 || bm.bmHeight > 256) {
        cleanup_bitmaps();
        return nullptr;
    }

    const int w = bm.bmWidth;
    const int h = bm.bmHeight;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    std::vector<uint8_t> pixels(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 0);
    HDC hdc = GetDC(nullptr);
    int lines = GetDIBits(hdc, ii.hbmColor, 0, static_cast<UINT>(h), pixels.data(), &bmi, DIB_RGB_COLORS);

    if (lines <= 0) {
        ReleaseDC(nullptr, hdc);
        cleanup_bitmaps();
        return nullptr;
    }

    bool has_alpha = false;
    for (size_t i = 3; i < pixels.size(); i += 4) {
        if (pixels[i] != 0) {
            has_alpha = true;
            break;
        }
    }
    if (!has_alpha && ii.hbmMask) {
        std::vector<uint8_t> mask(pixels.size(), 0);
        if (GetDIBits(hdc, ii.hbmMask, 0, static_cast<UINT>(h), mask.data(), &bmi, DIB_RGB_COLORS) > 0) {
            for (size_t i = 0; i < pixels.size(); i += 4) {
                pixels[i + 3] = (mask[i] == 0) ? 255 : 0;
            }
        } else {
            for (size_t i = 3; i < pixels.size(); i += 4) {
                pixels[i] = 255;
            }
        }
    }

    ReleaseDC(nullptr, hdc);
    cleanup_bitmaps();

    if (save_cache_path && !save_cache_path->empty()) {
        std::ofstream ofs{ std::filesystem::path(*save_cache_path), std::ios::binary | std::ios::trunc };
        if (ofs.is_open()) {
            uint32_t hdr[3] = { 0x55424943u, static_cast<uint32_t>(w), static_cast<uint32_t>(h) };
            ofs.write(reinterpret_cast<const char*>(hdr), sizeof(hdr));
            ofs.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
        }
    }

    return create_srv_from_bgra(pixels.data(), w, h);
}

} // namespace ub
