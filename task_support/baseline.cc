#include "fixture.hpp"
#include "libdwarf.h"
#include "dwarf.h"
#include <cassert>
#include <iostream>
static Dwarf_Unsigned val(Dwarf_Die die,unsigned code){Dwarf_Attribute a=nullptr;Dwarf_Unsigned v=0;Dwarf_Error e=nullptr;assert(dwarf_attr(die,code,&a,&e)==DW_DLV_OK);assert(dwarf_formudata(a,&v,&e)==DW_DLV_OK);dwarf_dealloc_attribute(a);return v;}
int main(){fixture::write(".task-build/base.elf");Dwarf_Debug dbg=nullptr;Dwarf_Error err=nullptr;assert(dwarf_init_path(".task-build/base.elf",nullptr,0,DW_GROUPNUMBER_ANY,nullptr,nullptr,&dbg,&err)==DW_DLV_OK);Dwarf_Die root=nullptr;assert(dwarf_offdie_b(dbg,20,1,&root,&err)==DW_DLV_OK);assert(val(root,DW_AT_byte_size)==16);Dwarf_Die m=nullptr;assert(dwarf_child(root,&m,&err)==DW_DLV_OK);assert(val(m,DW_AT_data_member_location)==0);Dwarf_Attribute a=nullptr;assert(dwarf_attr(m,DW_AT_type,&a,&err)==DW_DLV_OK);Dwarf_Off ref=0;Dwarf_Bool info=0;assert(dwarf_global_formref_b(a,&ref,&info,&err)==DW_DLV_OK);assert(info&&ref==51);dwarf_dealloc_attribute(a);Dwarf_Die sibling=nullptr;assert(dwarf_siblingof_b(dbg,m,1,&sibling,&err)==DW_DLV_OK);assert(val(sibling,DW_AT_data_member_location)==8);std::cout<<"DWARF root=20 bytes=16 next=0 value=8 pointer_die="<<ref<<"\n";dwarf_dealloc_die(sibling);dwarf_dealloc_die(m);dwarf_dealloc_die(root);assert(dwarf_finish(dbg)==DW_DLV_OK);std::cout<<"BASELINE_DIE_REFS_OK\n";}
