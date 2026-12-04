include(FetchContent)
FetchContent_Declare(
        Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG        v3.16.0
        GIT_SHALLOW    TRUE
)

FetchContent_MakeAvailable(Catch2)

function(coasio_add_test TEST_NAME)
    set(TARGET_NAME "test_${TEST_NAME}")
    add_executable(${TARGET_NAME} ${ARGN})
    target_include_directories(${TARGET_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(${TARGET_NAME} PRIVATE coasio Catch2::Catch2WithMain)

    include(Catch)
    catch_discover_tests(${TARGET_NAME} PROPERTIES TIMEOUT 60)
endfunction()

coasio_add_test(rt_basic runtime_basic.cpp)

# Sync
coasio_add_test(sync_oneshot sync/oneshot.cpp)
coasio_add_test(sync_semaphore sync/semaphore.cpp)

# Blocking
coasio_add_test(blocking_spawn_blocking blocking/spawn_blocking.cpp)

# Combinators
coasio_add_test(combinators_select combinators/select.cpp)
coasio_add_test(combinators_race combinators/race.cpp)
coasio_add_test(combinators_timeout combinators/timeout.cpp)
coasio_add_test(combinators_join combinators/join.cpp)

# IO
coasio_add_test(io_read io/bytes_mut.cpp)
coasio_add_test(io_buf_reader io/buf_reader.cpp)
coasio_add_test(io_buf_writer io/buf_writer.cpp)
coasio_add_test(io_buf_stream io/buf_stream.cpp)
coasio_add_test(io_framed io/framed.cpp)