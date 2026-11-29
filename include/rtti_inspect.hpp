#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
namespace elf {class ELF;}
namespace rtti {
struct Region { uint64_t address; std::vector<uint8_t> bytes; };
struct Kinds {uint64_t class_vptr, si_vptr, vmi_vptr;};
enum class Status {complete,incomplete,invalid};
enum class Verdict {none,unique,ambiguous,unknown,invalid};
struct Evidence {std::string space; uint64_t address; size_t width;};
struct Node {uint64_t typeinfo, address; std::string name; bool public_from_top;};
struct Edge {size_t parent, child; bool is_virtual, is_public; std::vector<Evidence> evidence;};
struct Result {
 Status status; Verdict verdict; uint64_t complete_object, dynamic_type;
 std::vector<Node> nodes; std::vector<Edge> edges; std::vector<size_t> candidates;
 std::vector<Evidence> missing; std::string detail;
};
Result inspect_object(const elf::ELF&,const std::vector<Region>&,
 uint64_t source_subobject,uint64_t wanted_typeinfo,Kinds,size_t max_nodes=4096);
}
