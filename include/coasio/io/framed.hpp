#ifndef COASIO_IO_FRAMED_HPP
#define COASIO_IO_FRAMED_HPP

#include <cassert>
#include <expected>
#include <optional>
#include <system_error>
#include <utility>

#include <asio/error.hpp>

#include "bytes_mut.hpp"
#include "concepts.hpp"

namespace coasio::io {

template <async_stream S, typename C, dynamic_buffer B = bytes_mut>
  requires codec<C, B>
class framed {
  task<io_result<size_t>> read_more() {
    if (read_buffer_.readable_bytes() >= max_buffer_size_) {
      // TODO: use coasio error
      co_return std::unexpected{std::make_error_code(std::errc::message_size)};
    }
    const auto r =
        co_await stream_.read_some(read_buffer_.writable_span(chunk_size_));
    if (r) {
      read_buffer_.commit(*r);
    }
    co_return r;
  }

public:
  using codec_type = C;
  using buffer_type = B;

  explicit framed(S stream, C codec, const size_t chunk_size = 1024,
                  const size_t max_buffer_size = 4096)
      : stream_(std::move(stream)), codec_(std::move(codec)),
        chunk_size_(chunk_size), max_buffer_size_(max_buffer_size) {
    assert(chunk_size_ > 0 && "chunk_size must be greater than zero.");
    assert(max_buffer_size_ >= chunk_size_ &&
           "max_buffer_size must be greater or equal to chunk_size");
  }

  framed(const framed &) = delete;
  framed &operator=(const framed &) = delete;

  framed(framed &&) = default;
  framed &operator=(framed &&) = default;

  task<io_result<std::optional<typename C::decode_type>>> read_frame() {
    for (;;) {
      auto view = read_buffer_.readable_span();
      const auto before = view.size();
      auto r = eof_ ? codec_.decode_eof(view) : codec_.decode(view);
      read_buffer_.advance(before - view.size());
      if (!r)
        co_return std::unexpected{r.error()};
      if (*r)
        co_return r;
      if (eof_)
        co_return std::nullopt;

      auto n = co_await read_more();
      if (!n) {
        if (n.error() != asio::error::eof)
          co_return std::unexpected{n.error()};
        eof_ = true;
      } else if (*n == 0) {
        eof_ = true;
      }
    }
  }

  task<io_result<void>> write_frame(const typename C::encode_type &frame) {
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
    co_return {};
  }

private:
  S stream_;
  B read_buffer_;
  B write_buffer_;
  C codec_;
  size_t chunk_size_;
  size_t max_buffer_size_;
  bool eof_{false};
};

} // namespace coasio::io

#endif // !COASIO_IO_FRAMED_HPP