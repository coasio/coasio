#ifndef COASIO_IO_BUF_READER_HPP
#define COASIO_IO_BUF_READER_HPP

#include <algorithm>
#include <cstddef>
#include <ranges>
#include <span>
#include <utility>

#include "bytes_mut.hpp"
#include "coasio/detail/byte_like.hpp"
#include "coasio/io/concepts.hpp"

namespace coasio::io {

/** Buffered asynchronous reader.

    Wraps an `async_read_stream` and a `dynamic_buffer`.

    `fill_buf()` returns a view of available data, filling from the
    underlying stream when the buffer is empty. Call `consume()` after
    processing data.

    @par Thread safety
        Not thread-safe.
*/
template <async_read_stream S, dynamic_buffer B = bytes_mut> class buf_reader {
public:
  explicit buf_reader(S stream, size_t buffer_capacity = 4096)
      : stream_(std::move(stream)), buffer_(buffer_capacity) {}
  explicit buf_reader(S stream, B buffer)
      : stream_(std::move(stream)), buffer_(std::move(buffer)) {}

  buf_reader(const buf_reader &) = delete;
  buf_reader &operator=(const buf_reader &) = delete;

  buf_reader(buf_reader &&) = default;
  buf_reader &operator=(buf_reader &&) = default;

  template <std::ranges::contiguous_range R>
    requires coasio::detail::byte_like<std::ranges::range_reference_t<R>> &&
             (!std::is_const_v<
                 std::remove_reference_t<std::ranges::range_reference_t<R>>>)
  auto read_some(R &&buffer) {
    return read_some(std::as_writable_bytes(
        std::span{std::ranges::data(buffer), std::ranges::size(buffer)}));
  }

  task<io_result<size_t>> read_some(std::span<std::byte> out) {
    if (out.empty())
      co_return 0;

    if (buffer_.empty() && out.size() >= buffer_.capacity())
      co_return co_await stream_.read_some(out);

    auto view = co_await fill_buf();
    if (!view)
      co_return std::unexpected{view.error()};

    const auto n = std::min(view->size(), out.size());
    std::ranges::copy_n(view->begin(), n, out.begin());
    consume(n);
    co_return n;
  }

  task<io_result<std::span<const std::byte>>> fill_buf() {
    if (buffer_.readable_bytes() != 0)
      co_return buffer_.readable_span();
    const auto r = co_await stream_.read_some(buffer_.writable_span());
    if (!r)
      co_return std::unexpected{r.error()};
    buffer_.commit(*r);
    co_return buffer_.readable_span();
  }

  void consume(size_t n) noexcept { buffer_.advance(n); }

  S &inner() noexcept { return stream_; }
  const S &inner() const noexcept { return stream_; }

private:
  S stream_;
  B buffer_;
};

} // namespace coasio::io

#endif // !COASIO_IO_BUF_READER_HPP