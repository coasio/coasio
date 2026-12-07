#ifndef COASIO_NET_TCP_LISTENER_HPP
#define COASIO_NET_TCP_LISTENER_HPP

#include <asio/bind_allocator.hpp>
#include <asio/ip/tcp.hpp>

#include "coasio/detail/async_op.hpp"
#include "coasio/detail/cancel_relay.hpp"
#include "coasio/detail/fwd.hpp"
#include "coasio/net/tcp/endpoint.hpp"
#include "coasio/net/tcp/socket.hpp"

namespace coasio::net::tcp {
class listener {
public:
  using wait_type = asio::ip::tcp::acceptor::wait_type;

  static listener create() {
    return listener{asio::ip::tcp::acceptor{detail::get_current_io_context()}};
  }

  static std::expected<listener, std::error_code>
  bind(endpoint ep, const bool reuse_address = true) {
    auto listener_ = create();
    asio::error_code ec;

    listener_.asio_handle().open(ep.asio_endpoint().protocol(), ec);
    if (ec)
      return std::unexpected{ec};

    if (reuse_address) {
      listener_.asio_handle().set_option(
          asio::ip::tcp::acceptor::reuse_address(true), ec);
      if (ec)
        return std::unexpected{ec};
    }

    listener_.asio_handle().bind(ep.asio_endpoint(), ec);
    if (ec)
      return std::unexpected{ec};
    return listener_;
  }

  auto accept() {
    struct listen_awaiter {
      asio::error_code ec_;
      listener &listener_;
      std::optional<socket> socket_;
      cancel_scope *scope_{nullptr};
      cancel_guard guard_;
      detail::cancel_relay relay_;

      explicit listen_awaiter(listener &listener)
          : listener_{listener}, socket_{std::nullopt} {}

      // See coasio::task::promise_type::await_transform(Awaitable &&a)
      void set_cancel_scope(cancel_scope *s) noexcept {
        guard_.bind(scope_ = s);
      }

      bool await_ready() noexcept {
        if (detail::already_cancelled(scope_)) {
          ec_ = coasio::error::cancelled;
          return true;
        }
        return false;
      }

      bool await_suspend(std::coroutine_handle<> h) noexcept {
        runtime *rt = detail::current_runtime();
        worker *w = detail::current_worker();
        assert(rt && "coasio: no current runtime bound to this thread");

        auto r = guard_.arm([this] { relay_.request_cancel(); });
        if (r == cancel_guard::arm_result::already_cancelled) {
          ec_ = asio::error::operation_aborted;
          return false;
        }

        auto alloc =
            detail::inline_op_allocator{scope_ ? scope_->op_buffer() : nullptr};
        listener_.asio_handle().async_accept(asio::bind_cancellation_slot(
            relay_.slot(),
            asio::bind_allocator(alloc,
                                 [this, h, w, rt](const asio::error_code &ec,
                                                  asio::ip::tcp::socket sock) {
                                   guard_.disarm();
                                   ec_ = ec;
                                   if (!ec_) {
                                     socket_ = socket{(std::move(sock))};
                                   }
                                   if (relay_.on_completed())
                                     detail::runtime_schedule_in(rt, w, h);
                                 })));
        return relay_.on_started();
      }

      std::expected<socket, std::error_code> await_resume() noexcept {
        guard_.disarm();
        if (ec_)
          return std::unexpected{ec_};
        return std::move(socket_.value());
      }
    };

    return listen_awaiter{*this};
  }

  std::expected<void, std::error_code>
  listen(const int backlog = asio::socket_base::max_listen_connections) {
    asio::error_code ec;
    acceptor_.listen(backlog, ec);
    if (ec)
      return std::unexpected{ec};
    return {};
  }

  auto wait(wait_type type) {
    return detail::async_op<void>([this, type]<typename Args>(Args &&token) {
      asio_handle().async_wait(type, std::forward<Args>(token));
    });
  }

  std::expected<void, std::error_code> close() {
    std::error_code ec_;
    acceptor_.close(ec_);
    if (ec_)
      return std::unexpected(ec_);
    return {};
  }

  [[nodiscard]] bool is_open() const { return acceptor_.is_open(); }

  std::expected<endpoint, std::error_code> local_endpoint() const noexcept {
    asio::error_code ec;
    auto ep = acceptor_.local_endpoint(ec);
    if (ec)
      return std::unexpected{ec};
    return endpoint{ep};
  }

  auto native_handle() noexcept { return acceptor_.native_handle(); }

  asio::ip::tcp::acceptor &asio_handle() noexcept { return acceptor_; }

private:
  explicit listener(asio::ip::tcp::acceptor acceptor)
      : acceptor_(std::move(acceptor)) {}
  asio::ip::tcp::acceptor acceptor_;
};
} // namespace coasio::net::tcp

#endif // !COASIO_NET_TCP_LISTENER_HPP
