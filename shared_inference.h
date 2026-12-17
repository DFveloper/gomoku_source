#pragma once
#include <mutex>
#include <chrono>
#include <atomic>
#include <condition_variable>

namespace gomoku {
// Both HTTP listeners share one FIFO. Only move generation holds a slot.
struct InferenceSlot {
    inline static std::mutex lock;
    inline static std::condition_variable ready;
    inline static unsigned long long next=0, serving=0;
    inline static std::atomic<bool> interrupt{false};
    inline static bool training=false;
    inline static std::chrono::steady_clock::time_point resumeAfter{};
    static void pauseTraining(int seconds) {
        std::lock_guard<std::mutex> guard(lock);
        resumeAfter=std::chrono::steady_clock::now()+std::chrono::seconds(seconds);
        if(seconds && training)interrupt=true;
        ready.notify_all();
    }
    explicit InferenceSlot(bool background=false) {
        std::unique_lock<std::mutex> guard(lock);
        if(background) {
            for(;;) {
                ready.wait(guard,[]{return next==serving && !training;});
                if(std::chrono::steady_clock::now()>=resumeAfter)break;
                auto until=resumeAfter;
                ready.wait_until(guard,until);
            }
            interrupt=false;
            training=true;
            return;
        }
        interrupt=true;
        const auto ticket=next++;
        ready.wait(guard,[ticket]{return ticket==serving && !training;});
    }
    InferenceSlot(const InferenceSlot&)=delete;
    ~InferenceSlot() {
        {std::lock_guard<std::mutex> guard(lock); if(training) training=false; else ++serving;}
        ready.notify_all();
    }
};
}
