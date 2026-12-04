#ifndef COASIO_IO_BUF_WRITER_HPP
#define COASIO_IO_BUF_WRITER_HPP

#include <algorithm>
#include <cstddef>
#include <ranges>
#include <span>
#include <utility>

#include "bytes_mut.hpp"
#include "coasio/detail/byte_like.hpp"
#include "coasio/io/concepts.hpp"

namespace coasio::io {

/** Buffered asynchronous writer.

    Wraps an `async_write_stream` and a `dynamic_buffer`.

    Data written via `write()` is accumulated in an internal buffer and
    flushed to the underlying stream when the buffer is full or when
    `flush()` is called.

    @par Thread safety
        Not thread-safe.
*/
template <async_write_stream S, dynamic_buffer B = bytes_mut> class buf_writer {
public:
  explicit buf_writer(S stream, size_t buffer_capacity = 4096)
      : stream_(std::move(stream)), buffer_(buffer_capacity) {}
  explicit buf_writer(S stream, B buffer)
      : stream_(std::move(stream)), buffer_(std::move(buffer)) {}

  buf_writer(const buf_writer &) = delete;
  buf_writer &operator=(const buf_writer &) = delete;

  buf_writer(buf_writer &&) = default;
  buf_writer &operator=(buf_writer &&) = default;

  template <std::ranges::contiguous_range R>
    requires coasio::detail::byte_like<std::ranges::range_reference_t<R>>
  auto write_some(const R &buffer) {
    return write_some(std::as_bytes(
        std::span{std::ranges::data(buffer), std::ranges::size(buffer)}));
  }

  task<io_result<size_t>> write_some(std::span<const std::byte> in) {
    if (buffer_.readable_bytes() + in.size() > buffer_.capacity()) {
      if (auto r = co_await flush(); !r)
        co_return std::unexpected{r.error()};
    }

    if (in.size() >= buffer_.capacity())
      co_return co_await stream_.write_some(in);

    auto view = buffer_.writable_span(in.size());
    std::ranges::copy_n(in.begin(), in.size(), view.begin());
    buffer_.commit(in.size());
    co_return in.size();
  }

  template <std::ranges::contiguous_range R>
    requires coasio::detail::byte_like<std::ranges::range_reference_t<R>>
  auto write(const R &buffer) {
    return write(std::as_bytes(
        std::span{std::ranges::data(buffer), std::ranges::size(buffer)}));
  }

  task<io_result<size_t>> write(std::span<const std::byte> buf) {
    size_t total_written = 0;
    while (!buf.empty()) {
      auto r = co_await write_some(buf);
      if (!r)
        co_return std::unexpected{r.error()};
      // a defensive check
      if (*r == 0)
        co_return std::unexpected{std::make_error_code(std::errc::io_error)};
      buf = buf.subspan(*r);
      total_written += *r;
    }
    co_return total_written;
  }

  task<io_result<void>> flush() {
    while (!buffer_.empty()) {
      auto r = co_await stream_.write_some(buffer_.readable_span());
      if (!r)
        co_return std::unexpected{r.error()};
      // TODO: make sure asio based IO streams don't return 0 with no error
      // a defensive check
      if (*r == 0)
        co_return std::unexpected{std::make_error_code(std::errc::io_error)};
      buffer_.advance(*r);
    }
    co_return {};
  }

  S &inner() noexcept { return stream_; }
  const S &inner() const noexcept { return stream_; }

private:
  S stream_;
  B buffer_;
};

} // namespace coasio::io

#endif // !COASIO_IO_BUF_WRITER_HPP