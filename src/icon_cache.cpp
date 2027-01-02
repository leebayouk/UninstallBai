#include "icon_cache.hpp"
#include "logic.hpp"
#include "resource.hpp"
#include "settings.hpp"
#include "win_utils.hpp"

#include <shellapi.h>
#include <algorithm>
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

HICON extract_hicon_from_paths(const std::string& display_icon, const std::string& uninstall_string) {
    std::wstring icon_path;
    int icon_idx = 0;
    if (parse_icon_spec(display_icon, icon_path, icon_idx)) {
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

    std::string expanded_uninst = wide_to_utf8(expand_env_w(utf8_to_wide(uninstall_string)));
    std::wstring exe = utf8_to_wide(extract_exe_path_utf8(expanded_uninst, true));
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

bool decode_hicon_to_bgra(HICON hicon, int& out_w, int& out_h, std::vector<uint8_t>& out_pixels) {
    out_w = 0;
    out_h = 0;
    out_pixels.clear();
    if (!hicon) return false;

    ICONINFO ii{};
    if (!GetIconInfo(hicon, &ii)) return false;

    auto cleanup_bitmaps = [&]() {
        if (ii.hbmColor) DeleteObject(ii.hbmColor);
        if (ii.hbmMask)  DeleteObject(ii.hbmMask);
    };

    if (!ii.hbmColor) {
        cleanup_bitmaps();
        return false;
    }

    BITMAP bm{};
    if (GetObjectW(ii.hbmColor, sizeof(bm), &bm) == 0 || bm.bmWidth <= 0 || bm.bmHeight <= 0 ||
        bm.bmWidth > 256 || bm.bmHeight > 256) {
        cleanup_bitmaps();
        return false;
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

    out_pixels.assign(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 0);
    HDC hdc = GetDC(nullptr);
    int lines = GetDIBits(hdc, ii.hbmColor, 0, static_cast<UINT>(h), out_pixels.data(), &bmi, DIB_RGB_COLORS);
    if (lines <= 0) {
        ReleaseDC(nullptr, hdc);
        cleanup_bitmaps();
        out_pixels.clear();
        return false;
    }

    bool has_alpha = false;
    for (size_t i = 3; i < out_pixels.size(); i += 4) {
        if (out_pixels[i] != 0) {
            has_alpha = true;
            break;
        }
    }
    if (!has_alpha && ii.hbmMask) {
        std::vector<uint8_t> mask(out_pixels.size(), 0);
        if (GetDIBits(hdc, ii.hbmMask, 0, static_cast<UINT>(h), mask.data(), &bmi, DIB_RGB_COLORS) > 0) {
            for (size_t i = 0; i < out_pixels.size(); i += 4) {
                out_pixels[i + 3] = (mask[i] == 0) ? 255 : 0;
            }
        } else {
            for (size_t i = 3; i < out_pixels.size(); i += 4) {
                out_pixels[i] = 255;
            }
        }
    }

    ReleaseDC(nullptr, hdc);
    cleanup_bitmaps();
    out_w = w;
    out_h = h;
    return true;
}

bool load_bgra_from_disk(const std::wstring& path, int& out_w, int& out_h, std::vector<uint8_t>& out_pixels) {
    std::ifstream ifs{ std::filesystem::path(path), std::ios::binary };
    if (!ifs.is_open()) return false;

    uint32_t hdr[3]{};
    ifs.read(reinterpret_cast<char*>(hdr), sizeof(hdr));
    if (!ifs.good() || hdr[0] != 0x55424943u) return false;
    int w = static_cast<int>(hdr[1]);
    int h = static_cast<int>(hdr[2]);
    if (w <= 0 || h <= 0 || w > 256 || h > 256) return false;

    out_pixels.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
    ifs.read(reinterpret_cast<char*>(out_pixels.data()), static_cast<std::streamsize>(out_pixels.size()));
    if (!ifs.good()) {
        out_pixels.clear();
        return false;
    }
    out_w = w;
    out_h = h;
    return true;
}

void save_bgra_to_disk(const std::wstring& path, int w, int h, const std::vector<uint8_t>& pixels) {
    if (path.empty() || w <= 0 || h <= 0 || pixels.empty()) return;
    std::ofstream ofs{ std::filesystem::path(path), std::ios::binary | std::ios::trunc };
    if (!ofs.is_open()) return;
    uint32_t hdr[3] = { 0x55424943u, static_cast<uint32_t>(w), static_cast<uint32_t>(h) };
    ofs.write(reinterpret_cast<const char*>(hdr), sizeof(hdr));
    ofs.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
}

} // namespace

void IconCache::init(ID3D11Device* device, HINSTANCE instance) {
    shutdown();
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

    stop_worker_ = false;
    worker_ = std::thread(&IconCache::worker_loop, this);
}

void IconCache::shutdown() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_worker_ = true;
        pending_queue_.clear();
        ready_queue_.clear();
    }
    cv_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
    in_flight_.store(0, std::memory_order_relaxed);
    cache_.clear();
    queued_ids_.clear();
    brand_srv_.Reset();
    default_srv_.Reset();
    device_ = nullptr;
}

void IconCache::clear_entries() {
    generation_.fetch_add(1, std::memory_order_acq_rel);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pending_queue_.clear();
        ready_queue_.clear();
    }
    cache_.clear();
    queued_ids_.clear();
}

bool IconCache::has_pending_loads() const {
    if (in_flight_.load(std::memory_order_acquire) > 0) return true;
    std::lock_guard<std::mutex> lock(mutex_);
    return !pending_queue_.empty() || !ready_queue_.empty();
}

void IconCache::begin_frame() {
    if (!device_) return;

    constexpr int kMaxUploadsPerFrame = 8;
    const uint64_t cur_gen = generation_.load(std::memory_order_acquire);

    for (int i = 0; i < kMaxUploadsPerFrame; ++i) {
        DecodedIcon decoded;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (ready_queue_.empty()) break;
            decoded = std::move(ready_queue_.front());
            ready_queue_.pop_front();
        }
        if (decoded.generation != cur_gen) continue;

        ComPtr<ID3D11ShaderResourceView> srv;
        if (!decoded.pixels.empty() && decoded.w > 0 && decoded.h > 0) {
            srv = create_srv_from_bgra(decoded.pixels.data(), decoded.w, decoded.h);
        }
        cache_[decoded.id] = srv;
        queued_ids_.erase(decoded.id);
    }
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

    if (queued_ids_.insert(app.id).second) {
        IconRequest req;
        req.id = app.id;
        req.display_icon = app.display_icon;
        req.uninstall_string = app.uninstall_string;
        req.generation = generation_.load(std::memory_order_acquire);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            pending_queue_.push_back(std::move(req));
        }
        cv_.notify_one();
    }

    return default_srv_ ? static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(default_srv_.Get())) : static_cast<ImTextureID>(0);
}

void IconCache::worker_loop() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    HRESULT com_hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool com_init = SUCCEEDED(com_hr);

    for (;;) {
        IconRequest req;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this]() { return stop_worker_ || !pending_queue_.empty(); });
            if (stop_worker_) break;
            req = std::move(pending_queue_.front());
            pending_queue_.pop_front();
        }

        if (req.generation != generation_.load(std::memory_order_acquire)) continue;

        in_flight_.fetch_add(1, std::memory_order_acq_rel);

        DecodedIcon out;
        out.id = req.id;
        out.generation = req.generation;

        std::wstring cache_file;
        bool loaded = false;
        if (!disk_cache_dir_.empty()) {
            cache_file = disk_cache_dir_ + L"\\" + utf8_to_wide(fnv1a_64_hex(req.id)) + L".bgra";
            loaded = load_bgra_from_disk(cache_file, out.w, out.h, out.pixels);
        }

        if (!loaded) {
            HICON hicon = extract_hicon_from_paths(req.display_icon, req.uninstall_string);
            if (hicon) {
                if (decode_hicon_to_bgra(hicon, out.w, out.h, out.pixels) && !cache_file.empty()) {
                    save_bgra_to_disk(cache_file, out.w, out.h, out.pixels);
                }
                DestroyIcon(hicon);
            }
        }

        if (req.generation == generation_.load(std::memory_order_acquire)) {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!stop_worker_) {
                ready_queue_.push_back(std::move(out));
            }
        }

        in_flight_.fetch_sub(1, std::memory_order_acq_rel);
    }

    if (com_init) CoUninitialize();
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

ComPtr<ID3D11ShaderResourceView> IconCache::create_srv_from_hicon(HICON hicon) {
    int w = 0, h = 0;
    std::vector<uint8_t> pixels;
    if (!decode_hicon_to_bgra(hicon, w, h, pixels)) return nullptr;
    return create_srv_from_bgra(pixels.data(), w, h);
}

} // namespace ub
