#pragma once

#include "types.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ub {

struct SizeResult {
    std::string id;
    uint64_t size_kb = 0;
};

class SizeScanner {
public:
    SizeScanner() = default;
    ~SizeScanner();

    SizeScanner(const SizeScanner&) = delete;
    SizeScanner& operator=(const SizeScanner&) = delete;

    void start(const std::vector<InstalledApp>& apps);
    void stop();

    bool poll_results(std::vector<SizeResult>& out);
    bool is_running() const { return running_.load(std::memory_order_acquire); }
    int completed_count() const { return completed_.load(std::memory_order_relaxed); }
    int total_count() const { return total_.load(std::memory_order_relaxed); }

private:
    struct Task {
        std::string id;
        std::wstring dir;
    };

    void worker_loop();

    std::thread worker_;
    std::atomic<bool> cancel_{false};
    std::atomic<bool> running_{false};
    std::atomic<int> completed_{0};
    std::atomic<int> total_{0};
    std::atomic<uint64_t> generation_{0};

    std::mutex mutex_;
    std::condition_variable cv_;
    bool shutdown_ = false;
    bool has_pending_ = false;
    std::vector<Task> pending_tasks_;
    std::vector<SizeResult> queue_;
};

} // namespace ub
