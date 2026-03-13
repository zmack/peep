#pragma once

/// @file message_queue.hpp
/// @brief Thread-safe generic queue backed by std::mutex + std::condition_variable.

#include <condition_variable>
#include <mutex>
#include <optional>
#include <queue>
#include <vector>

namespace peep {

/// A thread-safe FIFO queue supporting blocking and non-blocking pop operations.
/// @tparam T Element type. Must be movable.
template <typename T>
class MessageQueue {
public:
    MessageQueue() = default;

    // Not copyable, not movable (holds mutex / condvar).
    MessageQueue(const MessageQueue&)            = delete;
    MessageQueue& operator=(const MessageQueue&) = delete;
    MessageQueue(MessageQueue&&)                 = delete;
    MessageQueue& operator=(MessageQueue&&)      = delete;

    /// Push an item onto the queue and notify one waiting consumer.
    void push(T item) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            queue_.push(std::move(item));
        }
        cv_.notify_one();
    }

    /// Non-blocking pop.
    /// @return The front element wrapped in std::optional, or std::nullopt if empty.
    [[nodiscard]] std::optional<T> try_pop() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.empty()) {
            return std::nullopt;
        }
        T item = std::move(queue_.front());
        queue_.pop();
        return item;
    }

    /// Drain all currently available items in one shot (non-blocking).
    /// @return A vector containing every element that was in the queue.
    [[nodiscard]] std::vector<T> drain() {
        std::vector<T> result;
        std::lock_guard<std::mutex> lock(mutex_);
        while (!queue_.empty()) {
            result.push_back(std::move(queue_.front()));
            queue_.pop();
        }
        return result;
    }

    /// Blocking pop — waits until at least one item is available.
    /// @return The front element (moved out).
    T wait_and_pop() {
        std::unique_lock<std::mutex> lock(mutex_);
        cv_.wait(lock, [this] { return !queue_.empty(); });
        T item = std::move(queue_.front());
        queue_.pop();
        return item;
    }

    /// Returns true if the queue currently holds no items.
    [[nodiscard]] bool empty() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return queue_.empty();
    }

    /// Returns the number of items currently in the queue.
    [[nodiscard]] std::size_t size() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return queue_.size();
    }

private:
    mutable std::mutex      mutex_;
    std::condition_variable cv_;
    std::queue<T>           queue_;
};

} // namespace peep
