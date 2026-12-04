#ifndef COASIO_IO_CODECS_LINES_HPP
#define COASIO_IO_CODECS_LINES_HPP

#include <algorithm>
#include <span>
#include <string>

#include "coasio/io/bytes_mut.hpp"
#include "coasio/io/concepts.hpp"

namespace coasio::io::codecs {

class line_codec {
public:
  using decode_type = std::string;
  using encode_type = std::string_view;

  static io_result<std::optional<decode_type>>
  decode(std::span<const std::byte> &read_buf) {
    if (read_buf.empty()) {
      return std::nullopt;
    }

    const auto it = std::ranges::find(read_buf, std::byte{'\n'});

    if (it == read_buf.end()) {
      return std::nullopt;
    }

    const size_t line_len = std::distance(read_buf.begin(), it);

    std::string line(reinterpret_cast<const char *>(read_buf.data()), line_len);

    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }

    read_buf = read_buf.subspan(line_len + 1);

    return line;
  }

  static io_result<std::optional<decode_type>>
  decode_eof(std::span<const std::byte> &read_buf) {
    if (read_buf.empty()) {
      return std::nullopt;
    }

    std::string line(reinterpret_cast<const char *>(read_buf.data()),
                     read_buf.size());

    read_buf = read_buf.subspan(read_buf.size());

    return line;
  }

  template <dynamic_buffer B>
  static io_result<void> encode(const encode_type &msg, B &write_buf) {
    auto write_span = write_buf.writable_span(msg.size() + 1);
    auto msg_bytes = std::as_bytes(std::span{msg});
    std::ranges::copy_n(msg_bytes.begin(), msg_bytes.size(),
                        write_span.begin());
    write_span[msg.size()] = std::byte{'\n'};
    write_buf.commit(msg.size() + 1);
    return {};
  }
};

static_assert(codec<line_codec, bytes_mut>);

} // namespace coasio::io::codecs

#endif // !COASIO_IO_CODECS_LINES_HPP