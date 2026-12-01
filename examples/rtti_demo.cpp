// Recover the shared diamond fixture object and confirm that both virtual
// paths resolve to one A subobject at a single address.
#include <cstdint>
#include <iostream>
#include <vector>

#include "include/elf.hpp"
#include "include/rtti_inspect.hpp"
#include "task_support/fixture.hpp"

int main()
{
    fixture::write(".task-build/demo.elf");

    rtti::Result result;
    {
        elf::ELF image(".task-build/demo.elf");
        result = rtti::inspect_object(
            image,
            {{fixture::object_va, fixture::object()}},
            fixture::object_va + 16,
            fixture::leaf,
            {fixture::leaf_kind, fixture::si_kind, fixture::vmi_kind});
    }

    // The analysis result must be usable after the ELF image is released.
    if (result.status != rtti::Status::complete) return 1;
    if (result.verdict != rtti::Verdict::unique) return 1;
    if (result.complete_object != fixture::object_va) return 1;
    if (result.dynamic_type != fixture::root) return 1;

    // Find the single shared A subobject.
    uint64_t shared_a = 0;
    int a_count = 0;
    for (const rtti::Node& node : result.nodes)
    {
        if (node.typeinfo == fixture::leaf)
        {
            shared_a = node.address;
            ++a_count;
        }
    }
    if (a_count != 1) return 1;
    if (shared_a != 0x90000030) return 1;

    std::cout << "RTTI_DEMO top=0x" << std::hex << result.complete_object
              << " shared_A=0x" << std::hex << shared_a << "\n";
    return 0;
}
