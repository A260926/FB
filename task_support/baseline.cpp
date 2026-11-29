#include <coffi/coffi.hpp>
#include "fixture.hpp"
#include <iostream>
#include <stdexcept>
static void require(bool b) { if(!b)throw std::runtime_error("baseline assertion"); }
int main() {
    auto bytes=fixture::image(); auto input=fixture::stream(bytes); COFFI::coffi pe;
    require(pe.load(input)); require(pe.get_header()->get_machine()==0x8664);
    require(pe.get_optional_header()->get_magic()==0x20b);
    const auto& sections=pe.get_sections(); require(sections.get_count()==3);
    const auto& dirs=pe.get_directories(); require(dirs.get_count()==16);
    require(dirs[3]->get_virtual_address()==0x2000 && dirs[3]->get_size()==24);
    const auto* p=sections[1]->get_data(); require(p && sections[1]->get_data_size()==0x200);
    auto word=[&](size_t i){uint32_t x=0;for(size_t j=0;j<4;++j)x|=uint32_t(uint8_t(p[i+j]))<<(j*8);return x;};
    require(word(0)==0x1000 && word(8)==0x3000 && word(12)==0x1040 && word(20)==0x3000);
    const auto* x=sections[2]->get_data();require(x && uint8_t(x[1])==5 && uint8_t(x[5])==0x32);
    std::cout<<"PE_BASELINE machine=34404 sections=3 exception_rows=2 shared_unwind_rva=12288 prolog=5\n";
}
