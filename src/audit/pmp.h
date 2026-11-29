#ifndef RV8_AUDIT_PMP_H
#define RV8_AUDIT_PMP_H
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
namespace rv8audit {
struct State {
 std::array<uint32_t,32> x{};
 std::array<uint32_t,16> addr{};
 std::array<uint8_t,16> cfg{};
 uint32_t mstatus=0;
};
struct Range { uint64_t lo,hi; };
enum class Priv : unsigned { U=0,S=1,M=3 };
enum class Access : unsigned { Read=1,Write=2,Execute=4 };
struct Query { uint64_t address,size; Priv privilege; Access access; };
enum class Reason { Allow,NoMatch,Partial,Permission };
struct Decision { bool allowed; int winner; Reason reason; Priv effective; };
struct Span { uint64_t lo,hi; uint8_t permissions; int winner; };
struct CsrEvent {
 size_t offset; uint16_t csr; bool write_attempt;
 uint32_t before,requested,after,locked_mask;
 State state_after; std::vector<Span> spans;
};
struct Report {
 bool complete; State initial,final;
 std::vector<Span> initial_spans; std::vector<CsrEvent> events;
 size_t stop_offset; std::string diagnostic;
};
Decision Check(const State&,const Query&);
std::vector<Span> Map(const State&,const std::vector<Range>&);
Report Analyze(const std::vector<uint8_t>&,const State&,const std::vector<Range>&);
}
#endif
