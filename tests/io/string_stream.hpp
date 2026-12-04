#ifndef COASIO_TESTS_IO_STRING_STREAM_HPP
#define COASIO_TESTS_IO_STRING_STREAM_HPP

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

#include <asio/error.hpp>

#include <coasio/io/concepts.hpp>
#include <coasio/task.hpp>

namespace coasio::io::test {

/** In-memory bidirectional stream with separate read and write buffers.

    Satisfies `async_read_stream`, `async_write_stream`, and `async_stream`.
    Supports configurable chunk limits, EOF mode (`0` bytes vs
   `asio::error::eof`), error injection, and call counting for testing
   buffered/framed I/O.
*/
class string_stream {
public:
  explicit string_stream(std::string initial_read = {})
      : read_buf_(std::move(initial_read)) {}

  string_stream(const string_stream &) = delete;
  string_stream &operator=(const string_stream &) = delete;
  string_stream(string_stream &&) = default;
  string_stream &operator=(string_stream &&) = default;

  task<io_result<std::size_t>> read_some(std::span<std::byte> out) {
    ++read_calls_;

    if (read_error_) {
      auto ec = *read_error_;
      read_error_.reset();
      co_return std::unexpected{ec};
    }

    if (out.empty())
      co_return std::size_t{0};

    const std::size_t avail = read_buf_.size() - read_pos_;
    if (avail == 0) {
      if (eof_as_error_) {
        co_return std::unexpected{std::error_code{asio::error::eof}};
      }
      co_return std::size_t{0};
    }

    const std::size_t n = std::min({avail, out.size(), max_read_chunk_});
    std::memcpy(out.data(), read_buf_.data() + read_pos_, n);
    read_pos_ += n;
    co_return n;
  }

  task<io_result<std::size_t>> write_some(std::span<const std::byte> in) {
    ++write_calls_;

    if (write_error_) {
      auto ec = *write_error_;
      write_error_.reset();
      co_return std::unexpected{ec};
    }

    if (in.empty())
      co_return std::size_t{0};

    const std::size_t n = std::min(in.size(), max_write_chunk_);
    write_buf_.append(reinterpret_cast<const char *>(in.data()), n);
    co_return n;
  }

  void feed(const std::string_view data) {
    if (read_pos_ > 0) {
      read_buf_.erase(0, read_pos_);
      read_pos_ = 0;
    }
    read_buf_.append(data);
  }

  [[nodiscard]] std::string_view written() const noexcept { return write_buf_; }

  std::string take_written() {
    std::string out = std::move(write_buf_);
    write_buf_.clear();
    return out;
  }

  [[nodiscard]] std::size_t remaining_read() const noexcept {
    return read_buf_.size() - read_pos_;
  }

  [[nodiscard]] std::size_t read_calls() const noexcept { return read_calls_; }
  [[nodiscard]] std::size_t write_calls() const noexcept {
    return write_calls_;
  }

  void set_max_read_chunk(const std::size_t n) noexcept { max_read_chunk_ = n; }
  void set_max_write_chunk(const std::size_t n) noexcept {
    max_write_chunk_ = n;
  }
  void set_eof_as_error(const bool v) noexcept { eof_as_error_ = v; }

  void set_read_error(std::error_code ec) noexcept { read_error_ = ec; }
  void clear_read_error() noexcept { read_error_.reset(); }

  void set_write_error(std::error_code ec) noexcept { write_error_ = ec; }
  void clear_write_error() noexcept { write_error_.reset(); }

private:
  std::string read_buf_;
  std::size_t read_pos_{0};
  std::string write_buf_;

  std::size_t max_read_chunk_{std::numeric_limits<std::size_t>::max()};
  std::size_t max_write_chunk_{std::numeric_limits<std::size_t>::max()};
  bool eof_as_error_{true};

  std::optional<std::error_code> read_error_;
  std::optional<std::error_code> write_error_;

  std::size_t read_calls_{0};
  std::size_t write_calls_{0};
};

static_assert(async_read_stream<string_stream>);
static_assert(async_write_stream<string_stream>);
static_assert(async_stream<string_stream>);

} // namespace coasio::io::test

#endif // !COASIO_TESTS_IO_STRING_STREAM_HPP
