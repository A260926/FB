#include <iostream>
#include <sstream>
#include <stdexcept>
#include "include/elf.hpp"
#include "fixture.hpp"
#define REQUIRE(x) do{if(!(x))throw std::runtime_error(#x);}while(0)
int main(){
 fixture::write(".task-build/diamond.elf");
 elf::ELF image(".task-build/diamond.elf");
 std::ostringstream out;out<<image.header;
 REQUIRE(out.str().find("ELFCLASS64")!=std::string::npos);
 REQUIRE(out.str().find("ET_EXEC")!=std::string::npos);
 REQUIRE(out.str().find("Entry point:  0x400100")!=std::string::npos);
 REQUIRE(out.str().find("PHT count:    1")!=std::string::npos);
 const std::array<std::byte,8> raw={std::byte{0x18},std::byte{4},std::byte{0x40},std::byte{0},std::byte{0},std::byte{0},std::byte{0},std::byte{0}};
 const std::byte* p=raw.data();elf_types::Elf64_Addr addr(p);
 REQUIRE(addr.value()==0x400418 && p==raw.data()+8);
 std::cout<<"BASELINE header_class=64 entry=0x400100 phnum=1 word=0x400418\n";
 std::cout<<"GAP program-header traversal and RTTI object graph are absent\n";
}
