#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <coasio/io/codec/length_delimited.hpp>
#include <coasio/io/codec/lines.hpp>
#include <coasio/io/concepts.hpp>
#include <coasio/io/framed.hpp>
#include <coasio/runtime.hpp>

#include "string_stream.hpp"

using namespace std::string_view_literals;

using line_framed = coasio::io::framed<coasio::io::test::string_stream,
                                       coasio::io::codecs::line_codec>;
using len_framed =
    coasio::io::framed<coasio::io::test::string_stream,
                       coasio::io::codecs::length_delimited_codec>;

static_assert(coasio::io::framed_io<line_framed>);
static_assert(coasio::io::framed_io<len_framed>);

namespace {
template <typename T> T sync_run(coasio::task<T> t) {
  coasio::runtime rt{};
  return rt.block_on(std::move(t));
}

std::vector<std::byte> to_bytes(std::string_view sv) {
  auto sp = std::as_bytes(std::span{sv});
  return {sp.begin(), sp.end()};
}

std::string to_string(std::span<const std::byte> sp) {
  return {reinterpret_cast<const char *>(sp.data()), sp.size()};
}
} // namespace

TEST_CASE("framed line_codec decodes LF, CRLF, chunked reads, and EOF tail",
          "[io][framed][lines]") {
  sync_run([]() -> coasio::task<void> {
    coasio::io::test::string_stream ss{"alpha\nbeta\r\ngamma"};
    ss.set_max_read_chunk(2);

    line_framed f{std::move(ss), coasio::io::codecs::line_codec{}};

    auto f1 = co_await f.read_frame();
    REQUIRE(f1.has_value());
    REQUIRE(f1->has_value());
    CHECK(**f1 == "alpha");

    auto f2 = co_await f.read_frame();
    REQUIRE(f2.has_value());
    REQUIRE(f2->has_value());
    CHECK(**f2 == "beta");

    // Trailing bytes without '\n' are flushed via decode_eof.
    auto f3 = co_await f.read_frame();
    REQUIRE(f3.has_value());
    REQUIRE(f3->has_value());
    CHECK(**f3 == "gamma");

    // Clean EOF returns nullopt.
    auto f4 = co_await f.read_frame();
    REQUIRE(f4.has_value());
    CHECK_FALSE(f4->has_value());
  }());
}

TEST_CASE("framed line_codec handles asio::error::eof and write_frame",
          "[io][framed][lines]") {
  sync_run([]() -> coasio::task<void> {
    coasio::io::test::string_stream ss{"one\r\n"};
    ss.set_eof_as_error(true);
    ss.set_max_write_chunk(2);

    line_framed f{std::move(ss), coasio::io::codecs::line_codec{}};

    auto f1 = co_await f.read_frame();
    REQUIRE(f1.has_value());
    REQUIRE(f1->has_value());
    CHECK(**f1 == "one");

    auto f2 = co_await f.read_frame();
    REQUIRE(f2.has_value());
    CHECK_FALSE(f2->has_value());

    auto w1 = co_await f.write_frame("hello"sv);
    REQUIRE(w1.has_value());
    auto w2 = co_await f.write_frame("world"sv);
    REQUIRE(w2.has_value());
  }());
}

TEST_CASE("framed length_delimited_codec round-trips across chunked I/O",
          "[io][framed][length_delimited]") {
  sync_run([]() -> coasio::task<void> {
    coasio::io::test::string_stream writer_ss;
    writer_ss.set_max_write_chunk(3);

    // Encode two frames into a bytes_mut via length_delimited_codec,
    // feed them into a chunked stream, and decode them with framed.
    coasio::io::codecs::length_delimited_codec codec{1024};
    coasio::io::bytes_mut wire;
    auto msg1 = to_bytes("ping");
    auto msg2 = to_bytes("hello world");
    REQUIRE(codec.encode(msg1, wire).has_value());
    REQUIRE(codec.encode(msg2, wire).has_value());

    coasio::io::test::string_stream ss{to_string(wire.readable_span())};
    ss.set_max_read_chunk(1);

    len_framed f{std::move(ss), codec};

    auto r1 = co_await f.read_frame();
    REQUIRE(r1.has_value());
    REQUIRE(r1->has_value());
    CHECK(to_string(**r1) == "ping");

    auto r2 = co_await f.read_frame();
    REQUIRE(r2.has_value());
    REQUIRE(r2->has_value());
    CHECK(to_string(**r2) == "hello world");

    auto r3 = co_await f.read_frame();
    REQUIRE(r3.has_value());
    CHECK_FALSE(r3->has_value());

    auto w = co_await f.write_frame(msg1);
    REQUIRE(w.has_value());
  }());
}

TEST_CASE(
    "framed length_delimited_codec rejects truncated EOF and oversized frames",
    "[io][framed][length_delimited]") {
  sync_run([]() -> coasio::task<void> {
    // Truncated frame at EOF -> bad_message
    {
      coasio::io::test::string_stream ss{std::string("\x00\x00\x00\x05hi", 6)};
      len_framed f{std::move(ss), coasio::io::codecs::length_delimited_codec{}};
      auto r = co_await f.read_frame();
      REQUIRE_FALSE(r.has_value());
      CHECK(r.error() == std::make_error_code(std::errc::bad_message));
    }

    // Oversized frame -> message_size
    {
      coasio::io::test::string_stream ss{std::string("\x00\x00\x01\x00", 4)};
      len_framed f{std::move(ss),
                   coasio::io::codecs::length_delimited_codec{16}};
      auto r = co_await f.read_frame();
      REQUIRE_FALSE(r.has_value());
      CHECK(r.error() == std::make_error_code(std::errc::message_size));
    }

    // Line exceeding framed max_buffer_size -> message_size
    {
      coasio::io::test::string_stream ss{"0123456789abcdef"};
      line_framed f{std::move(ss), coasio::io::codecs::line_codec{}, 4, 8};
      auto r = co_await f.read_frame();
      REQUIRE_FALSE(r.has_value());
      CHECK(r.error() == std::make_error_code(std::errc::message_size));
    }
  }());
}
