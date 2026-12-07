#ifndef COASIO_TIME_HPP
#define COASIO_TIME_HPP

#include <chrono>
#include <coroutine>
#include <expected>

#include <asio/basic_waitable_timer.hpp>
#include <asio/bind_allocator.hpp>
#include <asio/bind_cancellation_slot.hpp>
#include <asio/error_code.hpp>
#include <asio/steady_timer.hpp>

#include "cancel_scope.hpp"
#include "detail/async_op.hpp"
#include "detail/cancel_relay.hpp"
#include "detail/fwd.hpp"
#include "detail/inline_op_allocator.hpp"

namespace coasio::time {
template <typename Clock = std::chrono::steady_clock> class timer {
public:
  using duration = Clock::duration;
  using time_point = Clock::time_point;

  explicit timer(asio::basic_waitable_timer<Clock> timer)
      : timer_(std::move(timer)) {}

  // creates a timer without setting an expiry time
  static timer create() noexcept {
    return timer{
        asio::basic_waitable_timer<Clock>{detail::get_current_io_context()}};
  }

  // creates a timer and sets the expiry time as an absolute time.
  static timer create(const time_point &expiry_time) noexcept {
    return timer{asio::basic_waitable_timer<Clock>{
        detail::get_current_io_context(), expiry_time}};
  }

  // creates a timer and sets the expiry time relative to now.
  static timer create(const duration &expiry_time) noexcept {
    return timer{asio::basic_waitable_timer<Clock>{
        detail::get_current_io_context(), expiry_time}};
  }

  /**
   * @throws asio::system_error Thrown on failure.
   */
  size_t cancel() { return timer_.cancel(); }

  /**
   * @throws asio::system_error Thrown on failure.
   */
  size_t cancel_one() { return timer_.cancel_one(); }

  /**
   * @throws asio::system_error Thrown on failure.
   */
  size_t expires_after(const duration &expiry_time) {
    return timer_.expires_after(expiry_time);
  }

  size_t expires_at(const time_point &expiry_time) {
    return timer_.expires_at(expiry_time);
  }

  time_point expiry() const { return timer_.expiry(); }

  auto wait() const noexcept {
    return detail::async_op<void>([this]<typename Args>(Args &&token) {
      asio_handle().async_wait(std::forward<Args>(token));
    });
  }

  asio::basic_waitable_timer<Clock> &asio_handle() noexcept { return timer_; }

private:
  asio::basic_waitable_timer<Clock> timer_;
};

inline auto sleep(const std::chrono::milliseconds ms) {
  struct sleep_awaiter {
    std::error_code ec_;
    std::chrono::milliseconds duration_;
    cancel_scope *scope_{nullptr};
    cancel_guard guard_;
    detail::cancel_relay relay_;
    std::unique_ptr<asio::steady_timer> timer_;

    explicit sleep_awaiter(const std::chrono::milliseconds duration)
        : duration_(duration) {}

    // See coasio::task::promise_type::await_transform(Awaitable &&a)
    void set_cancel_scope(cancel_scope *scope) noexcept {
      guard_.bind(scope_ = scope);
    }

    bool await_ready() noexcept {
      if (duration_.count() <= 0)
        return true;
      if (detail::already_cancelled(scope_)) {
        ec_ = coasio::error::cancelled;
        return true;
      }
      return false;
    }

    bool await_suspend(std::coroutine_handle<> h) noexcept {
      runtime *rt = detail::current_runtime();
      worker *w = detail::current_worker();
      assert(rt && "coasio: no current runtime bound to this thread");

      auto r = guard_.arm([this] { relay_.request_cancel(); });
      if (r == cancel_guard::arm_result::already_cancelled) {
        ec_ = coasio::error::cancelled;
        return false;
      }

      auto alloc =
          detail::inline_op_allocator{scope_ ? scope_->op_buffer() : nullptr};
      timer_ = std::make_unique<asio::steady_timer>(
          detail::get_current_io_context(), duration_);
      timer_->async_wait(asio::bind_cancellation_slot(
          relay_.slot(),
          asio::bind_allocator(alloc,
                               [this, h, w, rt](const asio::error_code &ec) {
                                 guard_.disarm();
                                 ec_ = ec;
                                 if (relay_.on_completed())
                                   detail::runtime_schedule_in(rt, w, h);
                               })));
      return relay_.on_started();
    }

    std::expected<void, std::error_code> await_resume() noexcept {
      guard_.disarm();
      if (ec_)
        return std::unexpected(ec_);
      return {};
    }
  };

  return sleep_awaiter{ms};
}
}; // namespace coasio::time

#endif // !COASIO_TIME_HPP
