#pragma once

#include "types.hpp"

#include <Windows.h>
#include <d3d11.h>
#include <imgui.h>
#include <wrl/client.h>

#include <string>
#include <unordered_map>

namespace ub {

class IconCache {
public:
    void init(ID3D11Device* device, HINSTANCE instance);
    void shutdown();
    void clear_entries();

    void begin_frame();
    bool has_pending_loads() const { return pending_loads_; }

    ImTextureID brand_icon() const;
    ImTextureID get_app_icon(const InstalledApp& app);

private:
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> create_srv_from_bgra(const uint8_t* pixels, int w, int h);
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> create_srv_from_hicon(HICON hicon, const std::wstring* save_cache_path = nullptr);
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> load_srv_from_disk_cache(const std::wstring& path);
    HICON extract_hicon_for_app(const InstalledApp& app);

    ID3D11Device* device_ = nullptr;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> brand_srv_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> default_srv_;
    std::unordered_map<std::string, Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> cache_;

    std::wstring disk_cache_dir_;
    int loads_this_frame_ = 0;
    bool pending_loads_ = false;
};

} // namespace ub
