/*
 * Self-test suite for the PDG1 pack graph harness.
 *
 * The implementation lives in task_tests/pack_graph_test.cc so the harness
 * tree (fuzzers/pack_graph) only needs this declarations header; the replay
 * binary links both translation units into one executable and `--self-test`
 * runs every case here.
 */
#ifndef INCLUDE_pack_graph_test_h__
#define INCLUDE_pack_graph_test_h__

#include <string>

namespace pack_graph_test {

/* Run all tests.  Returns the number of failures; `log`, if non-null,
 * receives one line per assertion. */
int run(std::string *log);

} /* namespace pack_graph_test */

#endif
