#include <iostream>
#include <stdexcept>
#include "include/elf.hpp"
#include "include/rtti_inspect.hpp"
#include "fixture.hpp"
int main(){
 fixture::write(".task-build/consumer.elf");rtti::Result r;
 {elf::ELF f(".task-build/consumer.elf");
  r=rtti::inspect_object(f,{{fixture::object_va,fixture::object()}},fixture::object_va+16,fixture::leaf,
      {fixture::leaf_kind,fixture::si_kind,fixture::vmi_kind});}
 if(r.status!=rtti::Status::complete||r.verdict!=rtti::Verdict::unique||r.complete_object!=fixture::object_va||
    r.dynamic_type!=fixture::root||r.nodes.size()!=4||r.edges.size()!=4||r.candidates.size()!=1) return 2;
 const auto& n=r.nodes.at(r.candidates.at(0));
 if(n.typeinfo!=fixture::leaf||n.address!=fixture::object_va+48||n.name!="1A"||!n.public_from_top)return 3;
 std::cout<<"RTTI_API top=0x90000000 shared_A=0x90000030 nodes=4 edges=4\n";
}
