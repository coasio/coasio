#ifndef COASIO_HPP
#define COASIO_HPP

#include "coasio/concepts.hpp"
#include "coasio/runtime.hpp"
#include "coasio/task.hpp"

namespace coasio {

template <typename Arg> auto spawn(Arg &&arg) {
  runtime *rt = runtime::current();
  if (!rt) {
    std::printf("coasio::spawn() called outside a coasio runtime; "
                "did you mean rt.spawn(...) instead?\n");
    std::terminate();
  }
  return rt->spawn(std::forward<Arg>(arg));
}

template <typename F> [[nodiscard]] auto spawn_blocking(F &&f) {
  runtime *rt = runtime::current();
  if (!rt) {
    std::printf("coasio::spawn_blocking() called outside a coasio runtime; "
                "did you mean rt.spawn_blocking(...) instead?\n");
    std::terminate();
  }
  return rt->spawn_blocking(std::forward<F>(f));
}

inline auto yield_now() {
  struct yield_awaiter {
    bool await_ready() const noexcept { return false; }
    void await_suspend(std::coroutine_handle<> h) const {
      detail::runtime_schedule_in(detail::current_runtime(),
                                  detail::current_worker(), h, true);
    }
    void await_resume() const noexcept {}
    // yield_now don't observe cancelation:
    // writing if(auto r = coaiso::yield_now(), !r) is ugly
    void set_cancel_scope(coasio::cancel_scope *) noexcept {} // await_transform
  };

  return yield_awaiter{};
}

}; // namespace coasio

#endif // !COASIO_HPP
