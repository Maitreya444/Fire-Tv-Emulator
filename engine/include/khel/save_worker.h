// save_worker.h — one background thread that does slow file work (compressing
// and writing saves) so the game thread never waits on storage.
#pragma once

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace khel {

class SaveWorker {
public:
    SaveWorker();
    ~SaveWorker();  // finishes every queued job, then stops

    SaveWorker(const SaveWorker&) = delete;
    SaveWorker& operator=(const SaveWorker&) = delete;

    // Jobs run one at a time, in the order they were queued.
    void post(std::function<void()> job);

    // Blocks until every job queued so far has finished.
    void wait_idle();

private:
    void loop();

    std::mutex mutex_;
    std::condition_variable wake_;
    std::condition_variable idle_;
    std::deque<std::function<void()>> jobs_;
    bool busy_ = false;
    bool stopping_ = false;
    std::thread thread_;  // declared last: starts after the members above exist
};

}  // namespace khel
