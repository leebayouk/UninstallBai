#pragma once

#include <atomic>
#include <string>

namespace ub {

struct UpdateInfo {
    bool available = false;
    std::string latest_version;
    std::string download_url;
    std::string sha256_url;
    std::string release_notes;
    std::string error;
};

struct UpdateApplyResult {
    bool applied = false;
    std::string error;
};

struct UpdateDownloadProgress {
    std::atomic<float> fraction{0.0f};
    std::atomic<bool> cancel{false};
};

void cleanup_previous_update_files();
UpdateInfo check_for_updates(const std::string& current_version, const std::string& github_repo);
UpdateApplyResult download_and_apply_update(const UpdateInfo& info, UpdateDownloadProgress& progress);

} // namespace ub
