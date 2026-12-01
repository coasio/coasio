#ifndef COASIO_IO_BUF_WRITER_HPP
#define COASIO_IO_BUF_WRITER_HPP

#include "bytes_mut.hpp"
#include "coasio/io/concepts.hpp"

namespace coasio::io {

template <async_write_stream S, dynamic_buffer B = bytes_mut> class buf_writer {
public:
  explicit buf_writer(S stream) : stream_(std::move(stream)), buffer_() {}
  explicit buf_writer(S stream, B buffer)
      : stream_(std::move(stream)), buffer_(std::move(buffer)) {}

  buf_writer(buf_writer &) = delete;

  task<io_result<size_t>> write(std::span<const std::byte> buf) {
    size_t total_written = 0;
    while (buf.size() > 0) {
      auto available = std::min(buf.size(), buffer_.writable_span().size());
      auto dist = buffer_.writable_span(available);
      std::ranges::copy(buf.begin(), available, dist.begin());
      buffer_.commit(dist.size());
      buf = buf.subspan(available);
      total_written += available;
      if (buffer_.writable_span().empty()) {
        auto r = co_await flush();
        if (!r) {
          co_return std::unexpected{r.error()};
        }
      }
    }
    co_return total_written;
  }

  task<io_result<void>> flush() {
    while (!buffer_.empty()) {
      auto r = co_await stream_.write_some(buffer_.readable_span());
      if (!r)
        co_return std::unexpected{r.error()};
      buffer_.advance(*r);
      if (*r == 0)
        co_return io_result<void>{};
    }
  }

  S &inner() { return stream_; }
  const S &inner() const { return stream_; }

private:
  S stream_;
  B buffer_;
};

} // namespace coasio::io

#endif // !COASIO_IO_BUF_WRITER_HPP