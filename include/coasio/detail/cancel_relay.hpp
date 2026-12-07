#ifndef COASIO_DETAIL_CANCEL_RELAY_HPP
#define COASIO_DETAIL_CANCEL_RELAY_HPP

#include <atomic>
#include <cassert>
#include <cstdint>
#include <thread>

#include <asio/cancellation_signal.hpp>

namespace coasio::detail {

/** Bridges coasio's cancellation mechanism (`cancel_scope` / `cancel_guard`)
    with Asio's (`cancellation_signal` / `cancellation_slot`).

    The two systems don't match: a `cancel_guard` can fire from any thread at
    any moment, but an Asio `cancellation_signal` must have its slot installed
    before `emit` fires and must not be `emit`-ed concurrently with the slot
    being torn down.
*/
class cancel_relay {
  enum : std::uint8_t {
    started = 1,
    cancel = 2,
    emitted = 4,
    emitting = 8,
    completed = 16
  };
  std::atomic<std::uint8_t> bits_{0};
  asio::cancellation_signal sig_;

  bool update(const std::uint8_t set, std::uint8_t &prev) noexcept {
    auto b = bits_.load(std::memory_order_acquire);
    bool claim;
    std::uint8_t n;
    do {
      n = static_cast<std::uint8_t>(b | set);
      claim = (n & started) && (n & cancel) && !(n & (completed | emitted));
      if (claim)
        n |= emitted | emitting;
    } while (!bits_.compare_exchange_weak(b, n, std::memory_order_acq_rel,
                                          std::memory_order_acquire));
    prev = b;
    return claim;
  }

  void emit_now() noexcept {
    sig_.emit(asio::cancellation_type::all);
    bits_.fetch_and(static_cast<std::uint8_t>(~emitting),
                    std::memory_order_release);
  }

public:
  cancel_relay() = default;
  cancel_relay(const cancel_relay &) = delete;
  cancel_relay &operator=(const cancel_relay &) = delete;

  // Movable only before await_suspend starts the operation.
  cancel_relay(cancel_relay &&o) noexcept {
    assert(o.bits_.load(std::memory_order_relaxed) == 0);
  }
  cancel_relay &operator=(cancel_relay &&o) noexcept {
    assert(o.bits_.load(std::memory_order_relaxed) == 0);
    bits_.store(0, std::memory_order_relaxed);
    return *this;
  }

  asio::cancellation_slot slot() noexcept { return sig_.slot(); }

  /// Called from the cancel_guard callback.
  void request_cancel() noexcept {
    std::uint8_t p;
    if (update(cancel, p))
      emit_now();
  }

  [[nodiscard]] bool on_started() noexcept {
    std::uint8_t p;
    const bool claimed = update(started, p);
    if (p & completed)
      return false;
    if (claimed)
      emit_now();
    return true;
  }

  [[nodiscard]] bool on_completed() noexcept {
    const auto p = bits_.fetch_or(completed, std::memory_order_acq_rel);
    if (p & emitting)
      while (bits_.load(std::memory_order_acquire) & emitting) {
        std::this_thread::yield();
      }
    return p & started;
  }
};

} // namespace coasio::detail

#endif // !COASIO_DETAIL_CANCEL_RELAY_HPP