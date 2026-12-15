// Catch2 registration only. Compile both the tests and the middleware as C.
#include <catch2/catch_test_macros.hpp>
#define ABF_CASE(name, description, tags)       \
  extern "C" int name(void);                    \
  TEST_CASE("ABF " description, "[abf]" tags) { \
    const int failed_line = name();             \
    INFO("test_abf.c line " << failed_line);    \
    REQUIRE(failed_line == 0);                  \
  }
ABF_CASE(abf_wire, "matches wire and CRC vectors", "[encoding]")
ABF_CASE(abf_limits, "rejects invalid writes without modifying storage", "[encoding]")
ABF_CASE(abf_roundtrip, "round trips all lengths and byte values", "[binary]")
ABF_CASE(abf_splits, "handles every split and empty reads", "[fragmentation]")
ABF_CASE(abf_events, "dispatches consecutive frames and errors in order", "[events]")
ABF_CASE(abf_buffers, "bounds writes and supports caller buffer reuse", "[buffers]")
ABF_CASE(abf_instances, "keeps interleaved readers independent", "[instances]")
ABF_CASE(abf_random, "handles seeded binary frames and noisy input", "[random]")
ABF_CASE(abf_integrity, "checks the header only", "[corruption]")
// Each reproducer returns a failing line for a single outstanding defect.
// An unexpected pass forces removal of the corresponding expected-failure tag.
ABF_CASE(abf_progress, "reports consumed bytes on frame completion", "[!shouldfail]")
ABF_CASE(abf_large_chunk, "consumes a 256-byte chunk", "[!shouldfail]")
ABF_CASE(abf_zero_length, "rejects zero size before writing past capacity", "[!shouldfail]")
ABF_CASE(abf_invalid_id, "rejects a zero service ID", "[!shouldfail]")
ABF_CASE(abf_invalid_size, "rejects a 255-byte frame", "[!shouldfail]")
ABF_CASE(abf_bad_code, "rejects an impossible MCOBS distance", "[!shouldfail]")
ABF_CASE(abf_resync, "recovers at sync inside a truncated header", "[!shouldfail]")
