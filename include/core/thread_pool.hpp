#pragma once

#include <atomic>
#include <deque>
#include <functional>
#include <mutex>

#ifdef __3DS__
#include <3ds.h>
#else
#include <condition_variable>
#include <thread>
#endif

namespace moonsky {

// Background worker queue that runs network/decoding jobs off the 60fps UI thread
// and delivers completion callbacks safely on the main thread via pumpMainThread().
class WorkerQueue {
public:
    WorkerQueue();
    ~WorkerQueue();

    void start(size_t stackSize = 128 * 1024);
    void stop();

    // Enqueue work to execute on background worker thread; optional onComplete runs on main thread
    void enqueue(std::function<void()> work, std::function<void()> onComplete = nullptr);

    // Enqueue a callback directly onto the main thread queue
    void postToMain(std::function<void()> fn);

    // Must be called every frame from the main UI thread
    void pumpMainThread(int maxCallbacks = 16);

    bool isBusy() const { return activeCount_.load() > 0; }
    int pendingCount() const { return activeCount_.load(); }

private:
    struct Task {
        std::function<void()> work;
        std::function<void()> onComplete;
    };

    void workerLoop();
    static void threadEntry(void* arg);

    std::atomic<bool> running_{false};
    std::atomic<int> activeCount_{0};

    std::deque<Task> tasks_;
    std::deque<std::function<void()>> mainQueue_;

#ifdef __3DS__
    Thread thread_ = nullptr;
    LightLock taskLock_;
    LightEvent wakeEvent_;
    LightLock mainLock_;
#else
    std::thread thread_;
    std::mutex taskMutex_;
    std::condition_variable taskCv_;
    std::mutex mainMutex_;
#endif
};

} // namespace moonsky
