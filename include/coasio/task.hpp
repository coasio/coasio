#ifndef COASIO_TASK_HPP
#define COASIO_TASK_HPP

#include <concepts>
#include <coroutine>
#include <exception>
#include <utility>

#include "coasio/cancel_scope.hpp"
#include "coasio/detail/task_outcome.hpp"
#include "coasio/detail/uncancellable.hpp"

namespace coasio {
template <typename T> class task {
public:
  struct promise_type {
    detail::task_outcome<T> outcome_;
    std::coroutine_handle<> continuation_;
    cancel_scope *scope_;

    task get_return_object() {
      return task{std::coroutine_handle<promise_type>::from_promise(*this)};
    }

    std::suspend_always initial_suspend() { return {}; }

    auto final_suspend() noexcept {
      struct final_awaiter {
        bool await_ready() const noexcept { return false; }

        std::coroutine_handle<>
        await_suspend(std::coroutine_handle<promise_type> h) noexcept {
          auto &p = h.promise();
          return (p.continuation_) ? p.continuation_ : std::noop_coroutine();
        }

        void await_resume() noexcept {}
      };
      return final_awaiter{};
    }

    template <typename U = T>
      requires std::constructible_from<T, U>
    void
    return_value(U &&value) noexcept(std::is_nothrow_constructible_v<T, U>) {
      outcome_.value.emplace(std::forward<U>(value));
    }
    void unhandled_exception() {
      outcome_.exception = std::current_exception();
    }

    template <typename U> auto await_transform(task<U> &&child) {
      auto &cp = child.handle().promise();
      cp.scope_ = scope_;
      return std::move(child);
    }

    template <typename Awaitable>
    auto await_transform(detail::uncancellable_awaitable<Awaitable> &&wrapped) {
      return std::move(wrapped.awaitable);
    }

    template <typename Awaitable>
    decltype(auto) await_transform(Awaitable &&a) {
      // Leaves (timers, sockets, etc.)
      if constexpr (requires { a.set_cancel_scope(scope_); }) {
        a.set_cancel_scope(scope_);
      } else {
        static_assert(sizeof(Awaitable) == 0,
                      "This awaitable don't have set_cancel_scope");
      }
      return std::forward<Awaitable>(a);
    }
  };

  auto operator co_await() & = delete;

  auto operator co_await() && noexcept {
    struct awaiter {
      std::coroutine_handle<promise_type> handle_;

      ~awaiter() {
        if (handle_)
          handle_.destroy();
      }

      bool await_ready() const noexcept { return !handle_ || handle_.done(); }

      std::coroutine_handle<>
      await_suspend(std::coroutine_handle<> caller) noexcept {
        handle_.promise().continuation_ = caller;
        return handle_;
      }

      T await_resume() {
        auto &p = handle_.promise();
        if (p.outcome_.exception)
          std::rethrow_exception(p.outcome_.exception);
        return std::move(*p.outcome_.value);
      }
    };
    return awaiter{std::exchange(handle_, nullptr)};
  }

  explicit task(std::coroutine_handle<promise_type> h) : handle_(h) {}

  task(task &&o) noexcept : handle_(std::exchange(o.handle_, {})) {}

  task &operator=(task &&o) noexcept {
    if (this != &o) {
      if (handle_) {
        handle_.destroy();
      }
      handle_ = std::exchange(o.handle_, {});
    }
    return *this;
  }

  task(const task &) = delete;

  task &operator=(const task &) = delete;

  ~task() {
    if (handle_)
      handle_.destroy();
  }

  [[nodiscard]] std::coroutine_handle<promise_type> handle() const noexcept {
    return handle_;
  }

  explicit operator bool() const { return handle_ && !handle_.done(); }

private:
  std::coroutine_handle<promise_type> handle_;
};

template <> class task<void> {
public:
  struct promise_type {
    detail::task_outcome<void> outcome_;
    std::coroutine_handle<> continuation_;
    cancel_scope *scope_;

    task get_return_object() {
      return task{std::coroutine_handle<promise_type>::from_promise(*this)};
    }

    std::suspend_always initial_suspend() { return {}; }

    auto final_suspend() noexcept {
      struct final_awaiter {
        bool await_ready() const noexcept { return false; }

        std::coroutine_handle<>
        await_suspend(std::coroutine_handle<promise_type> h) noexcept {
          auto &p = h.promise();
          return (p.continuation_) ? p.continuation_ : std::noop_coroutine();
        }

        void await_resume() noexcept {}
      };
      return final_awaiter{};
    }

    void return_void() {}

    void unhandled_exception() {
      outcome_.exception = std::current_exception();
    }

    template <typename U> auto await_transform(task<U> &&child) {
      auto &cp = child.handle().promise();
      cp.scope_ = scope_;
      return std::move(child);
    }

    template <typename Awaitable>
    auto await_transform(detail::uncancellable_awaitable<Awaitable> &&wrapped) {
      return std::move(wrapped.awaitable);
    }

    template <typename Awaitable>
    decltype(auto) await_transform(Awaitable &&a) {
      // Leaves (timers, sockets, etc.)
      if constexpr (requires { a.set_cancel_scope(scope_); }) {
        a.set_cancel_scope(scope_);
      } else {
        // TODO: To be replaced with a proper error mechanism that only triggers
        // in library tests
        static_assert(sizeof(Awaitable) == 0,
                      "This awaitable don't have set_cancel_scope");
      }
      return std::forward<Awaitable>(a);
    }
  };

  auto operator co_await() & = delete;

  auto operator co_await() && noexcept {
    struct awaiter {
      std::coroutine_handle<promise_type> handle_;

      ~awaiter() {
        if (handle_)
          handle_.destroy();
      }

      bool await_ready() const noexcept { return !handle_ || handle_.done(); }

      std::coroutine_handle<>
      await_suspend(std::coroutine_handle<> caller) noexcept {
        handle_.promise().continuation_ = caller;
        return handle_;
      }

      void await_resume() const {
        auto &p = handle_.promise();
        if (p.outcome_.exception)
          std::rethrow_exception(p.outcome_.exception);
      }
    };
    return awaiter{std::exchange(handle_, nullptr)};
  }

  explicit task(std::coroutine_handle<promise_type> h) : handle_(h) {}

  task(task &&o) noexcept : handle_(std::exchange(o.handle_, {})) {}

  task &operator=(task &&o) noexcept {
    if (this != &o) {
      if (handle_) {
        handle_.destroy();
      }
      handle_ = std::exchange(o.handle_, {});
    }
    return *this;
  }

  task(const task &) = delete;

  task &operator=(const task &) = delete;

  ~task() {
    if (handle_)
      handle_.destroy();
  }

  [[nodiscard]] std::coroutine_handle<promise_type> handle() const noexcept {
    return handle_;
  }

  explicit operator bool() const { return handle_ && !handle_.done(); }

private:
  std::coroutine_handle<promise_type> handle_;
};

template <typename T> struct is_task : std::false_type {};
template <typename T> struct is_task<task<T>> : std::true_type {};
template <typename T>
inline constexpr bool is_task_v = is_task<std::remove_cvref_t<T>>::value;

template <typename> struct task_value;
template <typename T> struct task_value<task<T>> {
  using type = T;
};
template <typename T> using task_value_t = task_value<T>::type;
} // namespace coasio

#endif // !COASIO_TASK_HPP
