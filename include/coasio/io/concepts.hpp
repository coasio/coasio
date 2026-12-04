#ifndef COASIO_IO_CONCEPTS_HPP
#define COASIO_IO_CONCEPTS_HPP

#include <concepts>
#include <cstddef>
#include <expected>
#include <optional>
#include <ranges>
#include <span>
#include <system_error>
#include <type_traits>
#include <utility>

#include "coasio/concepts.hpp"

namespace coasio::io {

template <typename T> using io_result = std::expected<T, std::error_code>;

/// basic buffers
template <typename R>
concept const_buffer_sequence =
    std::ranges::input_range<R> &&
    std::convertible_to<std::ranges::range_reference_t<R>,
                        std::span<const std::byte>>;

template <typename R>
concept mutable_buffer_sequence =
    std::ranges::input_range<R> &&
    std::convertible_to<std::ranges::range_reference_t<R>,
                        std::span<std::byte>>;

/// Utilities
template <typename B>
concept dynamic_buffer = requires(B &b, const B &cb, std::size_t n) {
  { cb.readable_span() } noexcept -> std::same_as<std::span<const std::byte>>;
  { cb.readable_bytes() } noexcept -> std::same_as<std::size_t>;
  { cb.empty() } noexcept -> std::same_as<bool>;
  { cb.capacity() } noexcept -> std::same_as<std::size_t>;
  { b.writable_span() } -> std::same_as<std::span<std::byte>>;
  { b.writable_span(n) } -> std::same_as<std::span<std::byte>>;
  { b.commit(n) } noexcept -> std::same_as<void>;
  { b.advance(n) } noexcept -> std::same_as<void>;
  { b.clear() } noexcept -> std::same_as<void>;
};

/// Raw IO

template <typename S>
concept async_read_stream = requires(S &s, std::span<std::byte> buf) {
  { s.read_some(buf) } -> awaitable_of<io_result<std::size_t>>;
};

template <typename S>
concept async_write_stream = requires(S &s, std::span<const std::byte> buf) {
  { s.write_some(buf) } -> awaitable_of<io_result<std::size_t>>;
};

template <typename S>
concept async_stream = async_read_stream<S> && async_write_stream<S>;

/// Buffered IO

template <typename S>
concept async_buf_read_stream =
    async_read_stream<S> && requires(S &s, std::size_t n) {
      { s.fill_buf() } -> awaitable_of<io_result<std::span<const std::byte>>>;
      { s.consume(n) } noexcept;
    };

template <typename S>
concept async_buf_write_stream =
    async_write_stream<S> && requires(S &s, std::span<const std::byte> buf) {
      { s.write(buf) } -> awaitable_of<io_result<std::size_t>>;
      { s.flush() } -> awaitable_of<io_result<void>>;
    };

template <typename S>
concept async_buf_stream =
    async_buf_read_stream<S> && async_buf_write_stream<S>;

/// Framing
template <typename C, typename B>
concept codec =
    dynamic_buffer<B> &&
    requires(C &c, std::span<const std::byte> &read_buf, B &write_buf) {
      typename C::decode_type;
      typename C::encode_type;

      {
        c.decode(read_buf)
      } -> std::same_as<io_result<std::optional<typename C::decode_type>>>;

      {
        c.decode_eof(read_buf)
      } -> std::same_as<io_result<std::optional<typename C::decode_type>>>;

      {
        c.encode(std::declval<const typename C::encode_type &>(), write_buf)
      } -> std::same_as<io_result<void>>;
    };

template <typename F>
concept framed_io = requires(F &f) {
  typename F::codec_type;
  typename F::buffer_type;

  typename F::codec_type::decode_type;
  typename F::codec_type::encode_type;
  {
    f.read_frame()
  } -> awaitable_of<
      io_result<std::optional<typename F::codec_type::decode_type>>>;

  {
    f.write_frame(std::declval<const typename F::codec_type::encode_type &>())
  } -> awaitable_of<io_result<void>>;
} && codec<typename F::codec_type, typename F::buffer_type>;
} // namespace coasio::io

#endif // !COASIO_IO_CONCEPTS_HPP