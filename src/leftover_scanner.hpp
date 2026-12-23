#pragma once

#include "types.hpp"
#include <atomic>
#include <vector>

namespace ub {

struct ScanProgress {
    std::atomic<float> fraction{0.0f};
    std::atomic<bool> cancel{false};
    std::atomic<int> found_count{0};
};

std::vector<LeftoverItem> scan_leftovers(
    const InstalledApp& app,
    bool include_uninstall_key,
    ScanProgress& progress,
    const std::vector<std::string>& other_install_dirs = {}
);

std::vector<LeftoverItem> scan_leftovers_batch(
    const std::vector<InstalledApp>& apps,
    ScanProgress& progress,
    const std::vector<std::string>& other_install_dirs = {}
);

CleanReport delete_leftovers(
    const std::vector<LeftoverItem>& items,
    bool use_recycle_bin
);

} // namespace ub
