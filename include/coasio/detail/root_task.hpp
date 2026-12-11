#ifndef COASIO_DETAIL_ROOT_TASK_HPP
#define COASIO_DETAIL_ROOT_TASK_HPP

#include <atomic>
#include <coroutine>
#include <cstdint>
#include <exception>
#include <utility>

#include "coasio/task.hpp"
#include "root_node.hpp"
#include "task_outcome.hpp"

namespace coasio::detail {

namespace root_task_state {
constexpr std::uint32_t JOIN_HANDLE_ALIVE = 1ul << 0;
constexpr std::uint32_t COMPLETED = 1ul << 1;
constexpr std::uint32_t WAITER_REGISTERED = 1ul << 2;
} // namespace root_task_state

template <typename T> struct root_promise_outcome {
  task_outcome<T> outcome_;

  template <typename U = T>
    requires std::constructible_from<T, U>
  void return_value(U &&value) noexcept(std::is_nothrow_constructible_v<T, U>) {
    outcome_.value.emplace(std::forward<U>(value));
  }
};

template <> struct root_promise_outcome<void> {
  task_outcome<void> outcome_;

  void return_void() noexcept {}
};

template <typename T> class root_task {
public:
  struct promise_type : root_node, root_promise_outcome<T> {
    std::atomic<std::uint32_t> state_{0};
    runtime *waiter_rt_{nullptr};
    worker *waiter_worker_{nullptr};
    std::coroutine_handle<> continuation_{nullptr};

    root_node *get_root_node() noexcept { return this; }

    root_task get_return_object() {
      return root_task{
          std::coroutine_handle<promise_type>::from_promise(*this)};
    }

    std::suspend_always initial_suspend() { return {}; }

    auto final_suspend() noexcept {
      struct final_awaiter {
        bool await_ready() const noexcept { return false; }

        void await_suspend(std::coroutine_handle<promise_type> h) noexcept {
          auto &p = h.promise();
          runtime_unregister_root(p.owner_rt_, &p);
          auto prev = p.state_.fetch_or(root_task_state::COMPLETED,
                                        std::memory_order_acq_rel);
          if ((prev & root_task_state::JOIN_HANDLE_ALIVE) == 0) {
            h.destroy();
            return;
          }
          if (prev & root_task_state::WAITER_REGISTERED) {
            runtime_schedule_in(p.waiter_rt_, p.waiter_worker_,
                                p.continuation_);
          }
        }

        void await_resume() noexcept {}
      };

      return final_awaiter{};
    }

    void unhandled_exception() {
      this->outcome_.exception = std::current_exception();
    }

    template <typename U> auto await_transform(task<U> &&child) {
      auto &cp = child.handle().promise();
      cp.scope_ = &scope_;
      return std::move(child);
    }
  };

  explicit root_task(std::coroutine_handle<promise_type> h) : handle_(h) {}

  ~root_task() {
    if (handle_) {
      handle_.destroy();
    }
  }

  root_task(const root_task &) = delete;
  root_task &operator=(const root_task &) = delete;

  root_task(root_task &&o) noexcept : handle_(std::exchange(o.handle_, {})) {}
  root_task &operator=(root_task &&o) noexcept {
    if (this != &o) {
      if (handle_) {
        handle_.destroy();
      }
      handle_ = std::exchange(o.handle_, {});
    }
    return *this;
  }

  [[nodiscard]] std::coroutine_handle<promise_type> release() noexcept {
    return std::exchange(handle_, nullptr);
  }

  [[nodiscard]] std::coroutine_handle<promise_type> handle() const noexcept {
    return handle_;
  }

  explicit operator bool() const { return handle_ && !handle_.done(); }

private:
  std::coroutine_handle<promise_type> handle_;
};

} // namespace coasio::detail

#endif // !COASIO_DETAIL_ROOT_TASK_HPP