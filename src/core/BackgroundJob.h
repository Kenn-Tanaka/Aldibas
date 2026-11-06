#pragma once
#include <chrono>
#include <functional>
#include <future>
#include <optional>
#include <stop_token>
#include <stdexcept>

namespace aldibas {
struct OperationCancelled : std::exception {
    const char* what() const noexcept override { return "Operation cancelled"; }
};
inline void checkCancellation(std::stop_token stop) {
    if(stop.stop_requested()) throw OperationCancelled{};
}

// UI-thread-owned scheduler. Only the worker function runs on another thread.
// References captured by tasks must outlive shutdown(), including on exceptions.
template<class T> class BackgroundJob {
public:
    using Task=std::function<T(std::stop_token)>;
    ~BackgroundJob() { shutdown(); }
    void request(Task task) {
        cancel();
        pending_=std::move(task);
        start();
    }
    void cancel() noexcept {
        ++generation_;
        stop_.request_stop();
        pending_={};
    }
    bool busy() const { return future_.valid() || bool(pending_); }
    std::optional<T> poll() {
        if(!future_.valid() || future_.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return {};
        const bool current=running_==generation_;
        std::optional<T> result;
        try { auto value=future_.get(); if(current) result.emplace(std::move(value)); }
        catch(...) { if(current) { start(); throw; } }
        start();
        return result;
    }
    void shutdown() noexcept {
        cancel();
        if(future_.valid()) { try { future_.get(); } catch(...) {} }
    }
private:
    void start() {
        if(future_.valid() || !pending_) return;
        stop_=std::stop_source{};
        auto task=std::move(pending_); pending_={};
        running_=generation_;
        future_=std::async(std::launch::async,[task=std::move(task),token=stop_.get_token()] {return task(token);});
    }
    uint64_t generation_{},running_{};
    std::stop_source stop_;
    Task pending_;
    std::future<T> future_;
};
}
