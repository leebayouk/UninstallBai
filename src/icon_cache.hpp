#pragma once

#include "types.hpp"

#include <Windows.h>
#include <d3d11.h>
#include <imgui.h>
#include <wrl/client.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ub {

class IconCache {
public:
    IconCache() = default;
    ~IconCache() { shutdown(); }

    IconCache(const IconCache&) = delete;
    IconCache& operator=(const IconCache&) = delete;

    void init(ID3D11Device* device, HINSTANCE instance);
    void shutdown();
    void clear_entries();

    void begin_frame();
    bool has_pending_loads() const;

    ImTextureID brand_icon() const;
    ImTextureID get_app_icon(const InstalledApp& app);

private:
    struct IconRequest {
        std::string id;
        std::string display_icon;
        std::string uninstall_string;
        uint64_t generation = 0;
    };

    struct DecodedIcon {
        std::string id;
        int w = 0;
        int h = 0;
        std::vector<uint8_t> pixels;
        uint64_t generation = 0;
    };

    void worker_loop();
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> create_srv_from_bgra(const uint8_t* pixels, int w, int h);
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> create_srv_from_hicon(HICON hicon);

    ID3D11Device* device_ = nullptr;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> brand_srv_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> default_srv_;
    std::unordered_map<std::string, Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> cache_;
    std::unordered_set<std::string> queued_ids_;

    std::wstring disk_cache_dir_;
    std::atomic<uint64_t> generation_{1};
    std::atomic<int> in_flight_{0};

    std::thread worker_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    bool stop_worker_ = false;
    std::deque<IconRequest> pending_queue_;
    std::deque<DecodedIcon> ready_queue_;
};

} // namespace ub
