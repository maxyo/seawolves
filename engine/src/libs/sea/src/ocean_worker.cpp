#include "ocean_worker.hpp"

namespace storm::sea::ocean
{
// The worker's own thread joins its helpers in the cascades' loop: two helpers make three threads for three cascades.
Worker::Worker() : helpers_(std::min(ParallelFor::defaultHelpers(), 2u)), thread_([this] { Loop(); })
{
}

Worker::~Worker()
{
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    thread_.join();
}

uint64_t Worker::Start(std::function<void()> job)
{
    uint64_t number;
    {
        std::lock_guard lock(mutex_);
        jobs_.push_back(std::move(job));
        number = ++started_;
    }
    wake_.notify_one();
    return number;
}

void Worker::Wait(uint64_t number)
{
    std::unique_lock lock(mutex_);
    done_.wait(lock, [this, number] { return finished_ >= number; });
}

void Worker::Wait()
{
    std::unique_lock lock(mutex_);
    done_.wait(lock, [this] { return finished_ == started_; });
}

void Worker::Loop()
{
    std::unique_lock lock(mutex_);
    for (;;)
    {
        wake_.wait(lock, [this] { return stop_ || !jobs_.empty(); });
        if (stop_)
            return;
        std::function<void()> job = std::move(jobs_.front());
        jobs_.pop_front();
        lock.unlock();
        job();
        lock.lock();
        finished_++;
        done_.notify_all();
    }
}
} // namespace storm::sea::ocean
