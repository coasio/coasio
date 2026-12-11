#ifndef COASIO_DETAIL_FWD_HPP
#define COASIO_DETAIL_FWD_HPP

#include <coroutine>

#include <asio/io_context.hpp>

namespace coasio {
class worker;
class runtime;

namespace detail {
// declared in runtime.hpp
void set_current_runtime(runtime *) noexcept;

runtime *current_runtime() noexcept;

worker *current_worker() noexcept;

asio::io_context &get_current_io_context() noexcept;

void runtime_schedule(runtime *rt, std::coroutine_handle<> h);

void runtime_schedule_in(runtime *rt, worker *w, std::coroutine_handle<> h,
                         bool yielding = false);

} // namespace detail
} // namespace coasio

#endif // !COASIO_DETAIL_FWD_HPP
