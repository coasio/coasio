#ifndef COASIO_DETAIL_INLINE_OP_ALLOCATOR_HPP
#define COASIO_DETAIL_INLINE_OP_ALLOCATOR_HPP

#include <atomic>
#include <cstddef>

namespace coasio::detail {

struct inline_op_buffer {
  alignas(std::max_align_t) std::byte data[256];
  std::atomic<bool> in_use{false};
};

template <typename T = void> class inline_op_allocator {
public:
  using value_type = T;

  constexpr inline_op_allocator() noexcept = default;
  explicit constexpr inline_op_allocator(inline_op_buffer *buf) noexcept
      : buf_(buf) {}

  template <typename U>
  explicit constexpr inline_op_allocator(
      const inline_op_allocator<U> &o) noexcept
      : buf_(o.buf_) {}

  [[nodiscard]] T *allocate(std::size_t n) const {
    const std::size_t bytes = n * sizeof(T);
    if (buf_ && bytes <= sizeof(buf_->data)) {
      bool expected = false;
      if (buf_->in_use.compare_exchange_strong(expected, true,
                                               std::memory_order_acquire,
                                               std::memory_order_relaxed)) {
        return reinterpret_cast<T *>(buf_->data);
      }
    }
    return static_cast<T *>(
        ::operator new(bytes, std::align_val_t{alignof(std::max_align_t)}));
  }

  void deallocate(T *p, const std::size_t n) const noexcept {
    if (buf_ && reinterpret_cast<std::byte *>(p) == buf_->data) {
      buf_->in_use.store(false, std::memory_order_release);
      return;
    }
    ::operator delete(p, n * sizeof(T),
                      std::align_val_t{alignof(std::max_align_t)});
  }

  template <typename U>
  constexpr bool operator==(const inline_op_allocator<U> &o) const noexcept {
    return buf_ == o.buf_;
  }

private:
  template <typename> friend class inline_op_allocator;
  inline_op_buffer *buf_ = nullptr;
};

} // namespace coasio::detail

#endif // !COASIO_DETAIL_INLINE_OP_ALLOCATOR_HPP