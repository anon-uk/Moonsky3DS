#include "core/thread_pool.hpp"

namespace moonsky {

WorkerQueue::WorkerQueue() {
#ifdef __3DS__
    LightLock_Init(&taskLock_);
    LightLock_Init(&mainLock_);
    LightEvent_Init(&wakeEvent_, RESET_ONESHOT);
#endif
}

WorkerQueue::~WorkerQueue() {
    stop();
}

void WorkerQueue::start(size_t stackSize) {
    if (running_.exchange(true)) return;
#ifdef __3DS__
    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    // Run slightly lower priority than main UI thread so 60fps stays smooth
    s32 workerPrio = prio + 1;
    if (workerPrio > 0x3F) workerPrio = 0x3F;
    // Pin background network/image decoding to dedicated Core 2 on New 3DS for rock-solid 60fps UI!
    bool isNew3ds = false;
    APT_CheckNew3DS(&isNew3ds);
    s32 coreId = isNew3ds ? 2 : -2;
    thread_ = threadCreate(&WorkerQueue::threadEntry, this, stackSize, workerPrio, coreId, false);
    if (!thread_ && coreId != -2) {
        thread_ = threadCreate(&WorkerQueue::threadEntry, this, stackSize, workerPrio, -2, false);
    }
#else
    (void)stackSize;
    thread_ = std::thread(&WorkerQueue::workerLoop, this);
#endif
}

void WorkerQueue::stop() {
    if (!running_.exchange(false)) return;
#ifdef __3DS__
    LightEvent_Signal(&wakeEvent_);
    if (thread_) {
        threadJoin(thread_, U64_MAX);
        threadFree(thread_);
        thread_ = nullptr;
    }
#else
    taskCv_.notify_all();
    if (thread_.joinable()) {
        thread_.join();
    }
#endif
}

void WorkerQueue::enqueue(std::function<void()> work, std::function<void()> onComplete) {
    if (!work) return;
    activeCount_.fetch_add(1);
#ifdef __3DS__
    LightLock_Lock(&taskLock_);
    tasks_.push_back(Task{std::move(work), std::move(onComplete)});
    LightLock_Unlock(&taskLock_);
    LightEvent_Signal(&wakeEvent_);
#else
    {
        std::lock_guard<std::mutex> lk(taskMutex_);
        tasks_.push_back(Task{std::move(work), std::move(onComplete)});
    }
    taskCv_.notify_one();
#endif
}

void WorkerQueue::postToMain(std::function<void()> fn) {
    if (!fn) return;
#ifdef __3DS__
    LightLock_Lock(&mainLock_);
    mainQueue_.push_back(std::move(fn));
    LightLock_Unlock(&mainLock_);
#else
    std::lock_guard<std::mutex> lk(mainMutex_);
    mainQueue_.push_back(std::move(fn));
#endif
}

void WorkerQueue::pumpMainThread(int maxCallbacks) {
    for (int i = 0; i < maxCallbacks; ++i) {
        std::function<void()> fn;
#ifdef __3DS__
        LightLock_Lock(&mainLock_);
        if (!mainQueue_.empty()) {
            fn = std::move(mainQueue_.front());
            mainQueue_.pop_front();
        }
        LightLock_Unlock(&mainLock_);
#else
        {
            std::lock_guard<std::mutex> lk(mainMutex_);
            if (!mainQueue_.empty()) {
                fn = std::move(mainQueue_.front());
                mainQueue_.pop_front();
            }
        }
#endif
        if (!fn) break;
        fn();
    }
}

void WorkerQueue::threadEntry(void* arg) {
    static_cast<WorkerQueue*>(arg)->workerLoop();
}

void WorkerQueue::workerLoop() {
    while (running_.load()) {
        Task task;
        bool hasTask = false;
#ifdef __3DS__
        LightLock_Lock(&taskLock_);
        if (!tasks_.empty()) {
            task = std::move(tasks_.front());
            tasks_.pop_front();
            hasTask = true;
        }
        LightLock_Unlock(&taskLock_);
        if (!hasTask) {
            LightEvent_WaitTimeout(&wakeEvent_, 50 * 1000 * 1000LL);
            continue;
        }
#else
        {
            std::unique_lock<std::mutex> lk(taskMutex_);
            taskCv_.wait(lk, [&] { return !running_.load() || !tasks_.empty(); });
            if (!running_.load() && tasks_.empty()) break;
            if (!tasks_.empty()) {
                task = std::move(tasks_.front());
                tasks_.pop_front();
                hasTask = true;
            }
        }
#endif
        if (hasTask) {
            if (task.work) task.work();
            if (task.onComplete) postToMain(std::move(task.onComplete));
            activeCount_.fetch_sub(1);
        }
    }
}

} // namespace moonsky
