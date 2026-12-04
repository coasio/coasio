#ifndef COASIO_IO_CODEC_LENGTH_DELIMITED_HPP
#define COASIO_IO_CODEC_LENGTH_DELIMITED_HPP

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <limits>
#include <optional>
#include <ranges>
#include <span>
#include <system_error>
#include <vector>

#include "coasio/io/bytes_mut.hpp"
#include "coasio/io/concepts.hpp"

namespace coasio::io::codecs {

class length_delimited_codec {
public:
  using decode_type = std::vector<std::byte>;
  using encode_type = std::span<const std::byte>;

  explicit length_delimited_codec(const size_t max_frame_length = 8388608)
      : max_frame_length_(max_frame_length) {}

  io_result<std::optional<decode_type>>
  decode(std::span<const std::byte> &read_buf) const {
    if (read_buf.size() < sizeof(uint32_t)) {
      return std::nullopt;
    }

    // assuming the header length is encoded as an unsigned integer of 32 bits
    // in network endianness.
    uint32_t len = 0;
    std::memcpy(&len, read_buf.data(), sizeof(uint32_t));
    if (std::endian::native == std::endian::little) {
      len = std::byteswap(len);
    }

    if (len > max_frame_length_) {
      return std::unexpected{std::make_error_code(std::errc::message_size)};
    }

    if (read_buf.size() - sizeof(uint32_t) < len) {
      return std::nullopt;
    }

    std::vector<std::byte> out(len);
    std::ranges::copy_n(read_buf.data() + sizeof(uint32_t), len, out.begin());
    read_buf = read_buf.subspan(len + sizeof(uint32_t));
    return out;
  }

  io_result<std::optional<decode_type>>
  decode_eof(std::span<const std::byte> &read_buf) const {
    if (auto r = decode(read_buf); !r || r->has_value() || read_buf.empty()) {
      return r;
    }

    return std::unexpected{std::make_error_code(std::errc::bad_message)};
  }

  template <dynamic_buffer B>
  io_result<void> encode(const encode_type &msg, B &write_buf) const {
    if (msg.size() > std::numeric_limits<uint32_t>().max() ||
        msg.size() > max_frame_length_) {
      return std::unexpected{std::make_error_code(std::errc::message_size)};
    }

    auto write_span = write_buf.writable_span(msg.size() + sizeof(uint32_t));

    uint32_t len = static_cast<uint32_t>(msg.size());
    if (std::endian::native == std::endian::little) {
      len = std::byteswap(len);
    }

    std::memcpy(write_span.data(), &len, sizeof(uint32_t));
    std::ranges::copy_n(msg.data(), msg.size(),
                        write_span.data() + sizeof(uint32_t));
    write_buf.commit(msg.size() + sizeof(uint32_t));
    return {};
  }

private:
  size_t max_frame_length_;
};

static_assert(codec<length_delimited_codec, bytes_mut>);

} // namespace coasio::io::codecs

#endif // !COASIO_IO_CODEC_LENGTH_DELIMITED_HPP