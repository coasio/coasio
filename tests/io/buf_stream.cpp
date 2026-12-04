#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <span>
#include <string>
#include <string_view>

#include <coasio/io/buf_stream.hpp>
#include <coasio/io/concepts.hpp>
#include <coasio/runtime.hpp>

#include "string_stream.hpp"

using namespace std::string_view_literals;

using test_stream = coasio::io::buf_stream<coasio::io::test::string_stream>;
static_assert(coasio::io::async_buf_stream<test_stream>);

namespace {
template <typename T> T sync_run(coasio::task<T> t) {
  coasio::runtime rt{};
  return rt.block_on(std::move(t));
}

std::string_view as_sv(std::span<const std::byte> s) {
  return {reinterpret_cast<const char *>(s.data()), s.size()};
}
} // namespace

TEST_CASE("buf_stream supports independent buffered read and write",
          "[io][buf_stream]") {
  sync_run([]() -> coasio::task<void> {
    coasio::io::test::string_stream ss{"ping\npong\n"};
    ss.set_max_read_chunk(3);
    ss.set_max_write_chunk(2);
    coasio::io::buf_stream stream{std::move(ss), 16, 8};

    auto v1 = co_await stream.fill_buf();
    REQUIRE(v1.has_value());
    CHECK(as_sv(*v1) == "pin");
    CHECK(stream.read_pending() == 3);

    stream.consume(3);
    CHECK(stream.read_pending() == 0);

    std::string rest(7, '\0');
    auto r = co_await stream.read_some(rest);
    REQUIRE(r.has_value());
    CHECK(*r == 3);
    CHECK(rest.substr(0, *r) == "g\np");

    auto w1 = co_await stream.write("ok-"sv);
    REQUIRE(w1.has_value());
    CHECK(stream.write_pending() == 3);
    CHECK(stream.inner().written().empty());

    // Large write >= write_capacity (8) flushes "ok-" first; once the
    // remaining tail drops below 8 bytes under chunked writes, it is buffered.
    auto w2 = co_await stream.write("0123456789"sv);
    REQUIRE(w2.has_value());
    CHECK(stream.write_pending() == 6);
    auto f = co_await stream.flush();
    REQUIRE(f.has_value());
    CHECK(stream.write_pending() == 0);
    CHECK(stream.inner().written() == "ok-0123456789");
  }());
}

TEST_CASE("buf_stream handles sticky EOF after draining read buffer",
          "[io][buf_stream]") {
  sync_run([]() -> coasio::task<void> {
    coasio::io::test::string_stream ss{"hi"};
    ss.set_eof_as_error(false);
    coasio::io::buf_stream stream{std::move(ss), 16, 16};

    auto v1 = co_await stream.fill_buf();
    REQUIRE(v1.has_value());
    CHECK(as_sv(*v1) == "hi");
    stream.consume(2);

    auto v2 = co_await stream.fill_buf();
    REQUIRE(v2.has_value());
    CHECK(v2->empty());

    // Subsequent fill_buf / read_some stays at EOF without extra reads.
    const auto calls = stream.inner().read_calls();
    auto v3 = co_await stream.fill_buf();
    REQUIRE(v3.has_value());
    CHECK(v3->empty());
    CHECK(stream.inner().read_calls() == calls);

    std::string buf(4, '\0');
    auto r = co_await stream.read_some(buf);
    REQUIRE(r.has_value());
    CHECK(*r == 0);
    CHECK(stream.inner().read_calls() == calls);
  }());
}
