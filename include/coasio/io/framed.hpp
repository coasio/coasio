#ifndef COASIO_IO_FRAMED_HPP
#define COASIO_IO_FRAMED_HPP

#include <asio/error.hpp>

#include "bytes_mut.hpp"
#include "concepts.hpp"

namespace coasio::io {

template <async_stream S, typename C, dynamic_buffer B = bytes_mut>
  requires codec<C, B>
class framed {
  task<io_result<size_t>> read_more() {
    const auto r = co_await stream_.read_some(read_buffer_.writable_span(4069));
    if (r) {
      read_buffer_.commit(*r);
    }
    co_return r;
  }

public:
  using codec_type = C;
  using buffer_type = B;

  explicit framed(S stream, C codec)
      : stream_(std::move(stream)), codec_(std::move(codec)) {}

  framed(const framed &) = delete;
  framed &operator=(const framed &) = delete;
  framed(framed &&) = default;
  framed &operator=(framed &&) = default;

  task<io_result<std::optional<typename C::decode_type>>> read_frame() {
    for (;;) {
      auto view = read_buffer_.readable_span();
      const auto before = view.size();
      auto r = codec_.decode(view);
      read_buffer_.advance(before - view.size());
      if (!r)
        co_return std::unexpected{r.error()};
      if (*r)
        co_return r;

      auto n = co_await read_more();
      if (!n) {
        if (n.error() == asio::error::eof && read_buffer_.empty())
          co_return std::nullopt;
        co_return std::unexpected{n.error()};
      }
    }
  }

  task<io_result<void>> write_frame(typename C::encode_type frame) {
    if (auto r = codec_.encode(frame, write_buffer_); !r) {
      write_buffer_.clear();
      co_return std::unexpected{r.error()};
    }
    while (!write_buffer_.empty()) {
      auto n = co_await stream_.write_some(write_buffer_.readable_span());
      if (!n)
        co_return std::unexpected{n.error()};
      write_buffer_.advance(*n);
    }
  }

private:
  S stream_;
  B read_buffer_;
  B write_buffer_;
  C codec_;
};

} // namespace coasio::io

#endif // !COASIO_IO_FRAMED_HPP