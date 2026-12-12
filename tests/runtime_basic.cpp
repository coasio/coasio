#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <thread>

#include <coasio.hpp>
#include <coasio/time.hpp>

template <typename T> T sync_run(coasio::task<T> t) {
  coasio::runtime rt{};
  return rt.block_on(std::move(t));
}

// Scheduling

TEST_CASE("block_on runs a task and returns its value", "[runtime]") {
  coasio::runtime rt{};
  int result = rt.block_on([]() -> coasio::task<int> { co_return 42; }());
  REQUIRE(result == 42);
}

TEST_CASE("spawn runs on a worker thread, not the calling thread",
          "[runtime]") {
  coasio::runtime rt{};
  std::atomic<std::thread::id> worker_id{};
  auto main_id = std::this_thread::get_id();

  auto h =
      rt.spawn([](std::atomic<std::thread::id> *wid) -> coasio::task<void> {
        wid->store(std::this_thread::get_id(), std::memory_order_release);
        co_return;
      }(&worker_id));

  rt.block_on(
      [](auto h_) -> coasio::task<void> { co_await h_.join(); }(std::move(h)));

  REQUIRE(worker_id.load() != std::thread::id{});
  REQUIRE(worker_id.load() != main_id);
}

TEST_CASE("multiple spawned tasks all complete", "[runtime]") {
  constexpr int N = 20;
  coasio::runtime rt{};
  std::atomic<int> count{0};

  std::vector<coasio::JoinHandle<void>> handles;
  for (int i = 0; i < N; ++i) {
    handles.push_back(rt.spawn([&count] -> coasio::task<void> {
      count.fetch_add(1, std::memory_order_relaxed);
      co_return;
    }));
  }

  rt.block_on([&handles] -> coasio::task<void> {
    for (auto &h : handles)
      co_await h.join();
  });

  REQUIRE(count.load() == N);
}

TEST_CASE("spawn keeps the callable's captures alive", "[runtime]") {
  static std::atomic release{false};
  release = false;

  coasio::runtime rt{};
  auto token = std::make_shared<int>(42);
  const std::weak_ptr alive = token;

  auto h = rt.spawn([token = std::move(token)]() -> coasio::task<void> {
    release.wait(false);
    co_return;
  });

  const bool kept = !alive.expired();
  release = true;
  release.notify_all();

  rt.block_on([&h]() -> coasio::task<void> { co_await h.join(); });
  REQUIRE(kept);
}

// JoinHandle

TEST_CASE("join returns the task's return value", "[runtime]") {
  coasio::runtime rt{};
  auto h = rt.spawn([]() -> coasio::task<int> { co_return 7; }());

  const int r = rt.block_on([](auto h_) -> coasio::task<int> {
    co_return co_await h_.join();
  }(std::move(h)));

  REQUIRE(r == 7);
}

TEST_CASE("abort causes long sleep to return early", "[runtime]") {
  coasio::runtime rt{};

  std::atomic sleep_was_cancelled{false};

  auto h = rt.spawn([](std::atomic<bool> *swc) -> coasio::task<void> {
    const auto r = co_await coasio::time::sleep(
        std::chrono::minutes(60)); // 60 minutes to triger cmake timeout in case
    swc->store(!r.has_value(), std::memory_order_relaxed);
    co_return;
  }(&sleep_was_cancelled));

  std::this_thread::sleep_for(std::chrono::milliseconds(5));
  h.abort();

  rt.block_on([](auto h_) -> coasio::task<void> {
    co_return co_await h_.join();
  }(std::move(h)));

  REQUIRE(sleep_was_cancelled.load());
}

// Cancellation propagation

TEST_CASE("aborting a task does not interrupt its pending join()",
          "[runtime][cancel]") {
  coasio::runtime rt{};
  std::atomic<bool> child_finished{false};

  auto h =
      rt.spawn([](std::atomic<bool> *child_finished_ptr) -> coasio::task<void> {
        auto child =
            coasio::spawn([](std::atomic<bool> *ptr) -> coasio::task<void> {
              co_await coasio::time::sleep(std::chrono::milliseconds(50));
              ptr->store(true, std::memory_order_release);
              co_return;
            }(child_finished_ptr));

        co_await child.join();

        REQUIRE(child_finished_ptr->load(std::memory_order_acquire));
        co_return;
      }(&child_finished));

  std::this_thread::sleep_for(std::chrono::milliseconds(10));

  h.abort();

  rt.block_on(
      [](auto h_) -> coasio::task<void> { co_await h_.join(); }(std::move(h)));

  REQUIRE(child_finished.load(std::memory_order_acquire));
}

// Timer / sleep

TEST_CASE("sleep returns true after the deadline", "[runtime][time]") {
  sync_run([]() -> coasio::task<void> {
    auto r = co_await coasio::time::sleep(std::chrono::milliseconds(1));
    REQUIRE(r.has_value());
  }());
}

TEST_CASE("sleep cancelled by scope abort returns cancelled error",
          "[runtime][time]") {
  coasio::runtime rt{};
  auto h = rt.spawn([]() -> coasio::task<void> {
    auto r = co_await coasio::time::sleep(std::chrono::seconds(60));
    REQUIRE_FALSE(r.has_value());
    REQUIRE(r.error() == asio::error::operation_aborted);
    co_return;
  }());

  rt.block_on([]() -> coasio::task<void> {
    co_await coasio::time::sleep(std::chrono::milliseconds(5));
  }());
  h.abort();
  rt.block_on(
      [](auto h_) -> coasio::task<void> { co_await h_.join(); }(std::move(h)));
}

// Runtime lifetime

TEST_CASE("runtime destruction cancels and cleans up all live tasks",
          "[runtime]") {
  std::atomic<bool> destroyed{false};

  struct Guard {
    std::atomic<bool> &flag;
    ~Guard() { flag.store(true, std::memory_order_relaxed); }
  };

  {
    coasio::runtime rt{};
    rt.spawn([&]() -> coasio::task<void> {
      Guard g{destroyed};
      co_await coasio::time::sleep(std::chrono::seconds(60));
      co_return;
    }());
    // rt goes out of scope -> cancels then waits for all tasks
  }

  REQUIRE(destroyed.load());
}
