#ifndef COASIO_IO_BUFFER_MUT_HPP
#define COASIO_IO_BUFFER_MUT_HPP

#include <cassert>
#include <cstddef>
#include <cstring>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

#include "coasio/io/concepts.hpp"

namespace coasio::io {

/** A contiguous mutable byte buffer with independent read and write positions.

    Provides a growable storage with `readable_span()` / `writable_span()`
    and the classic `commit` / `advance` interface. Compacts data when the
    read index crosses the midpoint of the storage.

    @par Thread safety
        Not thread-safe.
*/
class bytes_mut {
public:
  /** Construct with the given initial capacity.

      @param initial_capacity Initial size of the internal storage.
  */
  explicit bytes_mut(const size_t initial_capacity = 4096)
      : storage_(initial_capacity) {}
  ~bytes_mut() = default;

  bytes_mut(bytes_mut &&o) noexcept
      : storage_{std::move(o.storage_)},
        read_idx_(std::exchange(o.read_idx_, 0)),
        write_idx_(std::exchange(o.write_idx_, 0)) {}

  bytes_mut &operator=(bytes_mut &&o) noexcept {
    if (this != &o) {
      storage_ = std::move(o.storage_);
      read_idx_ = std::exchange(o.read_idx_, 0);
      write_idx_ = std::exchange(o.write_idx_, 0);
    }
    return *this;
  }

  bytes_mut(const bytes_mut &) = delete;
  bytes_mut &operator=(const bytes_mut &) = delete;

  /** Return a view of the currently readable bytes.

      @return A span covering the readable bytes.

      @par Lifetime
        Valid until `reserve()`, `writable_span()`, or `advance()`.
   */
  [[nodiscard]] std::span<const std::byte> readable_span() const noexcept {
    return {storage_.data() + read_idx_, write_idx_ - read_idx_};
  }

  /** Return the number of readable bytes. */
  [[nodiscard]] size_t readable_bytes() const noexcept {
    return write_idx_ - read_idx_;
  }

  /** Return the total capacity of the internal storage. */
  [[nodiscard]] size_t capacity() const noexcept { return storage_.size(); }

  /** Return `true` if there are no readable bytes. */
  [[nodiscard]] bool empty() const noexcept { return read_idx_ == write_idx_; }

  /** Return a writable view, compacting or growing the storage if necessary.

      @param min_bytes Minimum number of bytes required.
      @return A span covering at least `min_bytes` writable bytes.

      @par Lifetime
        Valid until a later `reserve()` or `writable_span()`.
  */
  [[nodiscard]] std::span<std::byte> writable_span(const size_t min_bytes = 0) {
    if (min_bytes > storage_.size() - write_idx_) {
      if (const size_t unread = write_idx_ - read_idx_;
          read_idx_ != 0 && min_bytes <= storage_.size() - unread) {
        std::memmove(storage_.data(), storage_.data() + read_idx_, unread);
        read_idx_ = 0;
        write_idx_ = unread;
      } else {
        storage_.resize(write_idx_ + min_bytes);
      }
    }
    return {storage_.data() + write_idx_, storage_.size() - write_idx_};
  }

  /** Make the most recently written bytes readable.

      @param bytes_written Number of bytes that were written into
                           the previous `writable_span()`.
  */
  void commit(const size_t bytes_written) noexcept {
    assert(write_idx_ + bytes_written <= storage_.size());
    write_idx_ += bytes_written;
  }

  /** Discard `bytes_consumed` bytes from the front of the buffer.

    Compacts the remaining data when the read index passes the midpoint
    of the storage.

      @param bytes_consumed Bytes to discard. Must not exceed
    `readable_bytes()`.
   */
  void advance(const size_t bytes_consumed) noexcept {
    assert(bytes_consumed <= readable_bytes());
    read_idx_ += bytes_consumed;
    if (read_idx_ == write_idx_) {
      clear();
    } else if (read_idx_ >= storage_.size() / 2) {
      const std::size_t unread = write_idx_ - read_idx_;
      std::memmove(storage_.data(), storage_.data() + read_idx_, unread);
      read_idx_ = 0;
      write_idx_ = unread;
    }
  }

  /** Discard all data and reset both indexes to zero. */
  void clear() noexcept {
    read_idx_ = 0;
    write_idx_ = 0;
  }

  /** Ensure the buffer can accept at least `additional` more bytes
      without reallocation.

      @param additional Minimum extra capacity required after `write_idx_`.
  */
  void reserve(const size_t additional) {
    if (const size_t required = write_idx_ + additional;
        required > storage_.size()) {
      storage_.resize(required);
    }
  }

private:
  std::vector<std::byte> storage_;
  size_t read_idx_{0};
  size_t write_idx_{0};
};

static_assert(dynamic_buffer<bytes_mut>);

} // namespace coasio::io

#endif // !COASIO_IO_BUFFER_MUT_HPP