/*
 * Shared test-one-input / custom-mutator logic used by the replay CLI and by
 * the libFuzzer adapter.
 */
#include "cli.h"

#include "mutator.h"
#include "replay.h"

#include <cstring>
#include <string>

namespace {

pack_graph::ReplayOptions default_options()
{
	return pack_graph::ReplayOptions();
}

} /* namespace */

int test_one_input(const uint8_t *data, size_t size, uint64_t seed,
		std::string *diagnostic)
{
	std::string text((const char *)data, size);
	pack_graph::ReplayReport report =
		pack_graph::replay_text(text, default_options(), seed);

	switch (report.outcome) {
	case pack_graph::ReplayReport::Outcome::IgnoredFormat:
		if (diagnostic)
			*diagnostic = "ignored: " + report.message;
		return 0;
	case pack_graph::ReplayReport::Outcome::DescriptionRejected:
		if (diagnostic)
			*diagnostic = "rejected: " + report.message;
		return 0;
	case pack_graph::ReplayReport::Outcome::Consistent:
		if (diagnostic)
			*diagnostic = report.normalized;
		return 0;
	case pack_graph::ReplayReport::Outcome::ExpectedReject:
		if (diagnostic)
			*diagnostic = report.normalized;
		return 0;
	case pack_graph::ReplayReport::Outcome::Diverged:
		if (diagnostic)
			*diagnostic = "DIVERGED node=" +
				std::to_string(report.failing_node) +
				" offset=" + std::to_string(report.failing_offset) +
				" step=" + std::to_string(report.failing_feed_step) +
				" stage=" + report.stage +
				" message=" + report.message;
		return 1;
	}
	return 1;
}

int custom_mutate(const uint8_t *input, size_t input_size, uint8_t *out,
		size_t max_size, unsigned int seed, size_t *out_size,
		std::string *diagnostic)
{
	if (max_size == 0) {
		if (diagnostic)
			*diagnostic = "MaxSize is zero";
		return -1;
	}

	std::string text((const char *)input, input_size);
	if (text.size() > kPackGraphMaxSize) {
		if (diagnostic)
			*diagnostic = "input exceeds MaxSize";
		return -1;
	}

	pack_graph::MutateResult result =
		pack_graph::mutate_graph(text, (uint64_t)seed, max_size);
	if (result.status != pack_graph::MutateResult::Status::Ok) {
		if (diagnostic)
			*diagnostic = "mutation not applied: " + result.reason;
		return -1;
	}
	if (result.text.size() > max_size) {
		if (diagnostic)
			*diagnostic = "mutated output exceeds MaxSize";
		return -1;
	}

	/* Move the new text.  `out` may alias `input`; the source string was
	 * copied above, so overwriting the buffer is safe. */
	memmove(out, result.text.data(), result.text.size());
	*out_size = result.text.size();
	if (diagnostic)
		*diagnostic = std::string("mutated kind=") +
			pack_graph::mutation_kind_name(result.kind);
	return 0;
}
