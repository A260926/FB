#ifndef RETURN_SLOTS_H
#define RETURN_SLOTS_H
#include <cstddef>
#include <cstdint>
#include <vector>
namespace stackaudit {
enum class Status { Safe, Corrupt, Incomplete, Invalid };
enum class Reason { None, ReturnBytes, StackPivot, Unsupported, Limit, OutOfRange, Decode };
struct Options { std::size_t max_states=10000; unsigned max_depth=8; };
struct Report {
 Status status=Status::Invalid;
 Reason reason=Reason::None;
 std::size_t fault_pc=0;
 std::size_t call_pc=0; // code length for root's synthetic return slot
 int slot_offset=0; // byte offset relative to initial RSP
 std::vector<std::size_t> witness;
 std::size_t states=0;
};
Report analyze(const std::uint8_t *code,std::size_t length,std::size_t entry,Options options={});
}
#endif
