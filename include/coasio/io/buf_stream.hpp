#ifndef COASIO_IO_BUF_STREAM_HPP
#define COASIO_IO_BUF_STREAM_HPP

#include <algorithm>
#include <cstddef>
#include <ranges>
#include <span>
#include <system_error>
#include <type_traits>
#include <utility>

#include "bytes_mut.hpp"
#include "coasio/detail/byte_like.hpp"
#include "coasio/io/concepts.hpp"

namespace coasio::io {

/** Duplex buffered asynchronous stream.

    Wraps a single `async_stream` and two independent `dynamic_buffer`s, one
    for reads, one for writes.

    @par Thread safety
        Not thread-safe.
*/
template <async_stream S, dynamic_buffer B = bytes_mut> class buf_stream {
public:
  explicit buf_stream(S stream, const size_t read_capacity = 4096,
                      const size_t write_capacity = 4096)
      : stream_(std::move(stream)), read_buffer_(read_capacity),
        write_buffer_(write_capacity) {}

  explicit buf_stream(S stream, B read_buffer, B write_buffer)
      : stream_(std::move(stream)), read_buffer_(std::move(read_buffer)),
        write_buffer_(std::move(write_buffer)) {}

  buf_stream(const buf_stream &) = delete;
  buf_stream &operator=(const buf_stream &) = delete;

  buf_stream(buf_stream &&) = default;
  buf_stream &operator=(buf_stream &&) = default;

  template <std::ranges::contiguous_range R>
    requires coasio::detail::byte_like<std::ranges::range_reference_t<R>> &&
             (!std::is_const_v<
                 std::remove_reference_t<std::ranges::range_reference_t<R>>>)
  auto read_some(R &&out) {
    return read_some(std::as_writable_bytes(
        std::span{std::ranges::data(out), std::ranges::size(out)}));
  }

  task<io_result<size_t>> read_some(std::span<std::byte> out) {
    if (out.empty())
      co_return size_t{0};

    if (eof_ && read_buffer_.empty())
      co_return size_t{0};

    if (read_buffer_.empty() && out.size() >= read_buffer_.capacity()) {
      auto r = co_await stream_.read_some(out);
      if (r && *r == 0)
        eof_ = true;
      co_return r;
    }

    auto view = co_await fill_buf();
    if (!view)
      co_return std::unexpected{view.error()};
    if (view->empty())
      co_return size_t{0};

    const auto n = std::min(view->size(), out.size());
    std::ranges::copy_n(view->begin(), n, out.begin());
    read_buffer_.advance(n);
    co_return n;
  }

  task<io_result<std::span<const std::byte>>> fill_buf() {
    if (read_buffer_.readable_bytes() != 0)
      co_return read_buffer_.readable_span();
    if (eof_)
      co_return std::span<const std::byte>{};

    auto writable = read_buffer_.writable_span();
    if (writable.empty())
      writable = read_buffer_.writable_span(4096);
    if (writable.empty())
      co_return std::unexpected{
          std::make_error_code(std::errc::no_buffer_space)};

    auto r = co_await stream_.read_some(writable);
    if (!r)
      co_return std::unexpected{r.error()};
    if (*r == 0) {
      eof_ = true;
      co_return std::span<const std::byte>{};
    }
    read_buffer_.commit(*r);
    co_return read_buffer_.readable_span();
  }

  void consume(const size_t n) noexcept { read_buffer_.advance(n); }

  template <std::ranges::contiguous_range R>
    requires coasio::detail::byte_like<std::ranges::range_reference_t<R>>
  auto write_some(const R &buffer) {
    return write_some(std::as_bytes(
        std::span{std::ranges::data(buffer), std::ranges::size(buffer)}));
  }

  task<io_result<size_t>> write_some(std::span<const std::byte> in) {
    if (in.empty())
      co_return size_t{0};

    const auto cap = write_buffer_.capacity();

    if (in.size() >= cap) {
      if (!write_buffer_.empty()) {
        if (auto r = co_await flush(); !r)
          co_return std::unexpected{r.error()};
      }
      co_return co_await stream_.write_some(in);
    }

    // Buffer would overflow: flush first.
    if (write_buffer_.readable_bytes() + in.size() > cap) {
      if (auto r = co_await flush(); !r)
        co_return std::unexpected{r.error()};
    }

    auto view = write_buffer_.writable_span(in.size());
    std::ranges::copy_n(in.begin(), in.size(), view.begin());
    write_buffer_.commit(in.size());
    co_return in.size();
  }

  template <std::ranges::contiguous_range R>
    requires coasio::detail::byte_like<std::ranges::range_reference_t<R>>
  auto write(const R &buffer) {
    return write(std::as_bytes(
        std::span{std::ranges::data(buffer), std::ranges::size(buffer)}));
  }

  task<io_result<size_t>> write(std::span<const std::byte> buf) {
    size_t total = 0;
    while (!buf.empty()) {
      auto r = co_await write_some(buf);
      if (!r)
        co_return std::unexpected{r.error()};
      if (*r == 0)
        co_return std::unexpected{std::make_error_code(std::errc::io_error)};
      buf = buf.subspan(*r);
      total += *r;
    }
    co_return total;
  }

  task<io_result<void>> flush() {
    while (!write_buffer_.empty()) {
      auto r = co_await stream_.write_some(write_buffer_.readable_span());
      if (!r)
        co_return std::unexpected{r.error()};
      if (*r == 0)
        co_return std::unexpected{std::make_error_code(std::errc::io_error)};
      write_buffer_.advance(*r);
    }
    co_return {};
  }

  S &inner() noexcept { return stream_; }
  const S &inner() const noexcept { return stream_; }

  [[nodiscard]] size_t read_pending() const noexcept {
    return read_buffer_.readable_bytes();
  }
  [[nodiscard]] size_t write_pending() const noexcept {
    return write_buffer_.readable_bytes();
  }

private:
  S stream_;
  B read_buffer_;
  B write_buffer_;
  bool eof_{false};
};

} // namespace coasio::io

#endif // !COASIO_IO_BUF_STREAM_HPP