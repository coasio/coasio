#ifndef COASIO_IO_BUF_READER_HPP
#define COASIO_IO_BUF_READER_HPP

#include "bytes_mut.hpp"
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
  explicit buf_reader(S stream) : stream_(std::move(stream)), buffer_() {}
  explicit buf_reader(S stream, B buffer)
      : stream_(std::move(stream)), buffer_(std::move(buffer)) {}

  buf_reader(buf_reader &) = delete;
  buf_reader &operator=(buf_reader &) = delete;

  buf_reader(buf_reader &&) = default;
  buf_reader &operator=(buf_reader &&) = default;

  task<io_result<std::span<const std::byte>>> fill_buf() {
    if (buffer_.readable_bytes() != 0)
      co_return buffer_.readable_span();
    const auto r = co_await stream_.read_some(buffer_.writable_span());
    if (!r)
      co_return std::unexpected{r.error()};
    buffer_.commit(*r);
    co_return buffer_.readable_span();
  }

  void consume(size_t n) { buffer_.advance(n); }

  S &inner() { return stream_; }
  const S &inner() const { return stream_; }

private:
  S stream_;
  B buffer_;
};

// static_assert(async_buf_read_stream<buf_reader>);

} // namespace coasio::io

#endif // !COASIO_IO_BUF_READER_HPP