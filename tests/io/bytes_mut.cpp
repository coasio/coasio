#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cassert>

#include <coasio/io/bytes_mut.hpp>

TEST_CASE("Initial state", "[io][bytes_mut]") {
  constexpr auto kSize = 64;
  coasio::io::bytes_mut buf{kSize};

  REQUIRE(buf.readable_bytes() == 0);
  REQUIRE(buf.empty());
  REQUIRE(buf.readable_span().empty());

  REQUIRE(buf.writable_span().size() == kSize);
  REQUIRE(buf.capacity() == kSize);
}

TEST_CASE("write", "[io][bytes_mut]") {
  constexpr auto kSize = 64;
  coasio::io::bytes_mut buf{kSize};

  constexpr char _data[] = "hello";
  std::span data = {reinterpret_cast<const std::byte *>(_data),
                    sizeof(_data) - 1};

  std::memcpy(buf.writable_span(data.size()).data(), data.data(), data.size());
  buf.commit(data.size());

  REQUIRE(buf.readable_bytes() == data.size());
  REQUIRE(buf.readable_span().size() == data.size());
  REQUIRE(std::ranges::equal(buf.readable_span(), data));
  const std::byte *readable_offset = buf.readable_span().data();

  const size_t kAdvance = data.size() - 2;
  buf.advance(kAdvance);

  REQUIRE(buf.readable_bytes() == 2);
  REQUIRE(buf.readable_span().size() == 2);
  REQUIRE(buf.readable_span().data() == readable_offset + kAdvance);

  buf.advance(2);
  REQUIRE(buf.readable_bytes() == 0);
  REQUIRE(buf.readable_span().empty());
  REQUIRE(buf.empty());

  REQUIRE(buf.writable_span().size() == kSize);
  REQUIRE(buf.capacity() == kSize);
}

TEST_CASE("Headroom reclamation", "[io][bytes_mut]") {
  constexpr auto kSize = 64;
  coasio::io::bytes_mut buf{kSize};

  const std::byte *start_offset = buf.writable_span().data();

  std::memcpy(buf.writable_span(60).data() + 55, "HELLO", 5);
  buf.commit(60);
  buf.advance(55);

  const auto span = buf.writable_span(59);

  REQUIRE(span.size() >= 59);
  REQUIRE(buf.readable_span().data() == start_offset);
  REQUIRE(buf.capacity() == kSize);
  REQUIRE(
      std::ranges::equal(buf.readable_span(),
                         std::as_bytes(std::span{std::string_view{"HELLO"}})));
}

TEST_CASE("Growth when truly full", "[io][bytes_mut]") {
  constexpr auto kSize = 10;
  coasio::io::bytes_mut buf{kSize};

  std::memcpy(buf.writable_span(8).data(), "___HELLO", 8);
  buf.commit(8);
  buf.advance(3);

  const auto span = buf.writable_span(64);

  REQUIRE(span.size() >= 64);
  REQUIRE(buf.capacity() >= 69);
  REQUIRE(buf.readable_bytes() == 5);
  REQUIRE(
      std::ranges::equal(buf.readable_span(),
                         std::as_bytes(std::span{std::string_view{"HELLO"}})));
}