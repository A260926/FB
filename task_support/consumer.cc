#include "layout_compare.hh"
#include <cassert>
#include <iostream>
int main(){
 auto eq=dwarf_layout::compare(".task-build/base.elf",20,".task-build/base.elf",20);
 assert(eq.verdict==dwarf_layout::Verdict::compatible);
 auto ne=dwarf_layout::compare(".task-build/base.elf",12,".task-build/base.elf",51);
 assert(ne.verdict==dwarf_layout::Verdict::incompatible&&!ne.witnesses.empty());
 std::cout<<"LAYOUT_API_CONSUMER compatible=1 incompatible=1\n";
}
