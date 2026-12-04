#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <span>
#include <string_view>
#include <utility>

#include <coasio/io/bytes_mut.hpp>

using namespace std::string_view_literals;

// writable_span + commit
void write_bytes(coasio::io::bytes_mut &buf, std::string_view data) {
  auto bytes = std::as_bytes(std::span{data});
  std::ranges::copy(bytes, buf.writable_span(bytes.size()).begin());
  buf.commit(bytes.size());
}

auto as_bytes(std::string_view sv) { return std::as_bytes(std::span{sv}); }

TEST_CASE("commit exposes readable bytes", "[io][bytes_mut]") {
  constexpr std::size_t kSize = 64;
  coasio::io::bytes_mut buf{kSize};

  write_bytes(buf, "hello");

  CHECK(buf.readable_bytes() == 5);
  CHECK_FALSE(buf.empty());
  CHECK(std::ranges::equal(buf.readable_span(), as_bytes("hello"sv)));
  CHECK(buf.writable_span().size() == kSize - 5);
}

TEST_CASE("advance without compaction", "[io][bytes_mut]") {
  constexpr std::size_t kSize = 64;
  coasio::io::bytes_mut buf{kSize};

  write_bytes(buf, "hello");
  const std::byte *const readable = buf.readable_span().data();

  SECTION("partial advance keeps storage stable") {
    buf.advance(3);
    CHECK(buf.readable_bytes() == 2);
    CHECK(buf.readable_span().data() == readable + 3);
    CHECK(std::ranges::equal(buf.readable_span(), as_bytes("lo"sv)));
  }

  SECTION("full advance clears and resets") {
    buf.advance(5);
    CHECK(buf.readable_bytes() == 0);
    CHECK(buf.readable_span().empty());
    CHECK(buf.empty());
    CHECK(buf.writable_span().size() == kSize);
    CHECK(buf.capacity() == kSize);
  }
}

TEST_CASE("advance past midpoint compacts in place", "[io][bytes_mut]") {
  constexpr std::size_t kSize = 64;
  coasio::io::bytes_mut buf{kSize};

  const std::byte *const start = buf.writable_span().data();

  auto view = buf.writable_span(60);
  std::ranges::copy(as_bytes("HELLO"sv), view.begin() + 55);
  buf.commit(60);
  buf.advance(55);

  const auto span = buf.writable_span(59);

  CHECK(span.size() >= 59);
  CHECK(buf.readable_span().data() == start);
  CHECK(buf.capacity() == kSize);
  CHECK(std::ranges::equal(buf.readable_span(), as_bytes("HELLO"sv)));
}

TEST_CASE("grows when writable capacity is exhausted", "[io][bytes_mut]") {
  coasio::io::bytes_mut buf{10};

  write_bytes(buf, "___HELLO");
  buf.advance(3);

  const auto span = buf.writable_span(64);

  CHECK(span.size() >= 64);
  CHECK(buf.capacity() >= 69);
  CHECK(buf.readable_bytes() == 5);
  CHECK(std::ranges::equal(buf.readable_span(), as_bytes("HELLO"sv)));
}

TEST_CASE("reserve grows capacity without committing", "[io][bytes_mut]") {
  coasio::io::bytes_mut buf{16};
  buf.reserve(1024);

  CHECK(buf.capacity() >= 1024);
  CHECK(buf.empty());
  CHECK(buf.readable_bytes() == 0);
}

TEST_CASE("clear discards readable data", "[io][bytes_mut]") {
  constexpr std::size_t kSize = 64;
  coasio::io::bytes_mut buf{kSize};

  write_bytes(buf, "hello");
  buf.clear();

  CHECK(buf.empty());
  CHECK(buf.readable_bytes() == 0);
  CHECK(buf.writable_span().size() == kSize);
}

TEST_CASE("move construction preserves data, resets source",
          "[io][bytes_mut]") {
  coasio::io::bytes_mut src{64};
  write_bytes(src, "hello");

  const coasio::io::bytes_mut dst{std::move(src)};

  CHECK(std::ranges::equal(dst.readable_span(), as_bytes("hello"sv)));
  CHECK(src.empty());
  CHECK(src.readable_bytes() == 0);
}

TEST_CASE("move assignment preserves data, resets source", "[io][bytes_mut]") {
  coasio::io::bytes_mut a{64};
  write_bytes(a, "world");

  coasio::io::bytes_mut b{16};
  b = std::move(a);

  CHECK(std::ranges::equal(b.readable_span(), as_bytes("world"sv)));
  CHECK(a.empty());
  CHECK(a.readable_bytes() == 0);
}