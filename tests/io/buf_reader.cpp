#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <coasio/io/buf_reader.hpp>
#include <coasio/io/concepts.hpp>
#include <coasio/runtime.hpp>

#include "string_stream.hpp"

using namespace std::string_view_literals;

using test_reader = coasio::io::buf_reader<coasio::io::test::string_stream>;
static_assert(coasio::io::async_buf_read_stream<test_reader>);

namespace {
template <typename T> T sync_run(coasio::task<T> t) {
  coasio::runtime rt{};
  return rt.block_on(std::move(t));
}

std::string_view as_sv(std::span<const std::byte> s) {
  return {reinterpret_cast<const char *>(s.data()), s.size()};
}
} // namespace

TEST_CASE("buf_reader fill_buf and consume batch underlying reads",
          "[io][buf_reader]") {
  sync_run([]() -> coasio::task<void> {
    coasio::io::test::string_stream ss{"hello world"};
    coasio::io::buf_reader reader{std::move(ss), 64};

    auto v1 = co_await reader.fill_buf();
    REQUIRE(v1.has_value());
    CHECK(as_sv(*v1) == "hello world");
    CHECK(reader.inner().read_calls() == 1);

    // Partial consume should not trigger another read_some.
    reader.consume(6);
    auto v2 = co_await reader.fill_buf();
    REQUIRE(v2.has_value());
    CHECK(as_sv(*v2) == "world");
    CHECK(reader.inner().read_calls() == 1);

    // Exhausting buffer triggers a new read_some (EOF -> asio::error::eof).
    reader.consume(5);
    auto v3 = co_await reader.fill_buf();
    REQUIRE_FALSE(v3.has_value());
    CHECK(v3.error() == asio::error::eof);
    CHECK(reader.inner().read_calls() == 2);
  }());
}

TEST_CASE("buf_reader read_some handles chunked stream and range overloads",
          "[io][buf_reader]") {
  sync_run([]() -> coasio::task<void> {
    coasio::io::test::string_stream ss{"abcdefghij"};
    ss.set_max_read_chunk(3);
    coasio::io::buf_reader reader{std::move(ss), 16};

    // Empty output span returns 0 without touching the stream.
    std::array<std::byte, 0> empty_buf{};
    auto r0 = co_await reader.read_some(empty_buf);
    REQUIRE(r0.has_value());
    CHECK(*r0 == 0);
    CHECK(reader.inner().read_calls() == 0);

    // First read_some pulls 3 bytes from stream, returns up to 2.
    std::string out(2, '\0');
    auto r1 = co_await reader.read_some(out);
    REQUIRE(r1.has_value());
    CHECK(*r1 == 2);
    CHECK(out == "ab");

    // Remaining 1 byte in buffer is served without another stream read.
    std::vector<std::byte> vec(4);
    auto r2 = co_await reader.read_some(vec);
    REQUIRE(r2.has_value());
    CHECK(*r2 == 1);
    CHECK(as_sv(std::span{vec}.first(*r2)) == "c");
    CHECK(reader.inner().read_calls() == 1);
  }());
}

TEST_CASE("buf_reader read_some bypasses buffer when output >= capacity",
          "[io][buf_reader]") {
  sync_run([]() -> coasio::task<void> {
    coasio::io::test::string_stream ss{"0123456789abcdef"};
    coasio::io::buf_reader reader{std::move(ss), 8};

    std::string out(16, '\0');
    auto r = co_await reader.read_some(out);
    REQUIRE(r.has_value());
    CHECK(*r == 16);
    CHECK(out == "0123456789abcdef");
    CHECK(reader.inner().read_calls() == 1);
  }());
}

TEST_CASE("buf_reader propagates stream errors", "[io][buf_reader]") {
  sync_run([]() -> coasio::task<void> {
    coasio::io::test::string_stream ss{"data"};
    ss.set_read_error(std::make_error_code(std::errc::connection_reset));
    coasio::io::buf_reader reader{std::move(ss), 16};

    auto r = co_await reader.fill_buf();
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error() == std::make_error_code(std::errc::connection_reset));
  }());
}
