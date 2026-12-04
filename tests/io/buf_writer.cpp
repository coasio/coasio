#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <coasio/io/buf_writer.hpp>
#include <coasio/io/concepts.hpp>
#include <coasio/runtime.hpp>

#include "string_stream.hpp"

using namespace std::string_view_literals;

using test_writer = coasio::io::buf_writer<coasio::io::test::string_stream>;
static_assert(coasio::io::async_buf_write_stream<test_writer>);

namespace {
template <typename T> T sync_run(coasio::task<T> t) {
  coasio::runtime rt{};
  return rt.block_on(std::move(t));
}
} // namespace

TEST_CASE("buf_writer buffers small writes until flush", "[io][buf_writer]") {
  sync_run([]() -> coasio::task<void> {
    coasio::io::test::string_stream ss;
    coasio::io::buf_writer writer{std::move(ss), 16};

    auto w1 = co_await writer.write("hello "sv);
    REQUIRE(w1.has_value());
    CHECK(*w1 == 6);
    CHECK(writer.inner().write_calls() == 0);
    CHECK(writer.inner().written().empty());

    auto w2 = co_await writer.write("world"sv);
    REQUIRE(w2.has_value());
    CHECK(*w2 == 5);
    CHECK(writer.inner().write_calls() == 0);

    auto f = co_await writer.flush();
    REQUIRE(f.has_value());
    CHECK(writer.inner().write_calls() == 1);
    CHECK(writer.inner().written() == "hello world");
  }());
}

TEST_CASE("buf_writer flushes on overflow and handles partial stream writes",
          "[io][buf_writer]") {
  sync_run([]() -> coasio::task<void> {
    coasio::io::test::string_stream ss;
    ss.set_max_write_chunk(2);
    coasio::io::buf_writer writer{std::move(ss), 8};

    auto w1 = co_await writer.write("12345"sv);
    REQUIRE(w1.has_value());
    CHECK(writer.inner().written().empty());

    // 5 + 5 > 8 -> triggers flush of "12345" in 2-byte chunks, then buffers
    // "67890".
    auto w2 = co_await writer.write("67890"sv);
    REQUIRE(w2.has_value());
    CHECK(writer.inner().written() == "12345");

    auto f = co_await writer.flush();
    REQUIRE(f.has_value());
    CHECK(writer.inner().written() == "1234567890");
  }());
}

TEST_CASE("buf_writer large write flushes pending data first to preserve order",
          "[io][buf_writer]") {
  sync_run([]() -> coasio::task<void> {
    coasio::io::test::string_stream ss;
    coasio::io::buf_writer writer{std::move(ss), 8};

    auto w = co_await writer.write("head-"sv);
    REQUIRE(w.has_value());
    CHECK(writer.inner().written().empty());

    // >= capacity (8) -> flushes "head-" first, then writes "0123456789"
    // directly.
    auto r = co_await writer.write("0123456789"sv);
    REQUIRE(r.has_value());
    CHECK(*r == 10);
    CHECK(writer.inner().written() == "head-0123456789");
  }());
}

TEST_CASE("buf_writer propagates stream errors", "[io][buf_writer]") {
  sync_run([]() -> coasio::task<void> {
    coasio::io::test::string_stream ss;
    ss.set_write_error(std::make_error_code(std::errc::broken_pipe));
    coasio::io::buf_writer writer{std::move(ss), 8};

    auto w = co_await writer.write("abc"sv);
    REQUIRE(w.has_value());
    auto f = co_await writer.flush();
    REQUIRE_FALSE(f.has_value());
    CHECK(f.error() == std::make_error_code(std::errc::broken_pipe));
  }());
}
