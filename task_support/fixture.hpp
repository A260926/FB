#pragma once
#include <elf.h>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <stdexcept>
namespace fixture {
using Bytes=std::vector<unsigned char>;
template<class T> inline void store(Bytes& b,size_t off,const T& value) {
 if(off+sizeof(T)>b.size())throw std::runtime_error("fixture bounds");
 std::memcpy(b.data()+off,&value,sizeof(T));
}
inline Bytes tls(bool split=false,bool provider_only=false) {
 Bytes b(0x900,0);Elf64_Ehdr e={};std::memcpy(e.e_ident,ELFMAG,SELFMAG);e.e_ident[EI_CLASS]=ELFCLASS64;e.e_ident[EI_DATA]=ELFDATA2LSB;e.e_ident[EI_VERSION]=EV_CURRENT;
 e.e_type=ET_DYN;e.e_machine=EM_X86_64;e.e_version=EV_CURRENT;e.e_ehsize=sizeof(e);e.e_phoff=sizeof(e);e.e_phentsize=sizeof(Elf64_Phdr);e.e_phnum=2;e.e_shoff=0x600;e.e_shentsize=sizeof(Elf64_Shdr);e.e_shnum=7;e.e_shstrndx=1;store(b,0,e);
 Elf64_Phdr load={};load.p_type=PT_LOAD;load.p_flags=PF_R|PF_W;load.p_offset=0x400;load.p_vaddr=0x5000;load.p_filesz=0x100;load.p_memsz=0x200;load.p_align=1;store(b,64,load);
 Elf64_Phdr tls={};tls.p_type=PT_TLS;tls.p_flags=PF_R;tls.p_offset=0x480;tls.p_vaddr=0x5080;tls.p_filesz=0x10;tls.p_memsz=0x40;tls.p_align=16;store(b,64+sizeof(load),tls);
 const char names[]="\0.shstrtab\0.strtab\0.symtab\0.rela.got\0.tdata\0.tbss\0";std::string ns(names,sizeof(names));std::memcpy(b.data()+0x180,names,sizeof(names));
 const char symbols[]="\0tls_cell\0tls_bss\0";std::memcpy(b.data()+0x200,symbols,sizeof(symbols));
 auto section=[&](unsigned i,const char* name,uint32_t type,uint64_t flags,uint64_t address,uint64_t offset,uint64_t size,uint32_t link,uint64_t entsize){Elf64_Shdr s={};s.sh_name=ns.find(name);s.sh_type=type;s.sh_flags=flags;s.sh_addr=address;s.sh_offset=offset;s.sh_size=size;s.sh_link=link;s.sh_addralign=8;s.sh_entsize=entsize;store(b,0x600+i*sizeof(s),s);};
 section(1,".shstrtab",SHT_STRTAB,0,0,0x180,sizeof(names),0,0);section(2,".strtab",SHT_STRTAB,0,0,0x200,sizeof(symbols),0,0);section(3,".symtab",SHT_SYMTAB,0,0,0x240,3*sizeof(Elf64_Sym),2,sizeof(Elf64_Sym));
 section(4,".rela.got",provider_only?SHT_NULL:SHT_RELA,0,0,0x300,3*sizeof(Elf64_Rela),3,sizeof(Elf64_Rela));section(5,".tdata",SHT_PROGBITS,SHF_ALLOC|SHF_WRITE|SHF_TLS,0x5080,0x480,0x10,0,0);section(6,".tbss",SHT_NOBITS,SHF_ALLOC|SHF_WRITE|SHF_TLS,0x5090,0,0x30,0,0);
 Elf64_Sym cell={};cell.st_name=1;cell.st_info=ELF64_ST_INFO(STB_GLOBAL,STT_TLS);cell.st_other=STV_HIDDEN;cell.st_shndx=5;cell.st_value=8;cell.st_size=8;store(b,0x240+sizeof(cell),cell);
 Elf64_Sym zero=cell;zero.st_name=split?1:10;zero.st_shndx=split?5:6;zero.st_value=split?8:0x20;zero.st_size=split?8:4;store(b,0x240+2*sizeof(zero),zero);
 Elf64_Rela r={};r.r_offset=0x5000;r.r_info=ELF64_R_INFO(1,R_X86_64_DTPMOD64);store(b,0x300,r);r.r_offset=0x5008;r.r_info=ELF64_R_INFO(split?2:1,R_X86_64_DTPOFF64);r.r_addend=2;store(b,0x300+sizeof(r),r);r.r_offset=0x5010;r.r_info=ELF64_R_INFO(1,R_X86_64_TPOFF64);store(b,0x300+2*sizeof(r),r);
 for(unsigned i=0;i<16;++i)b[0x480+i]=static_cast<unsigned char>(0x40+i);
 return b;
}
inline void save(const std::string& path,const Bytes& b){std::ofstream f(path.c_str(),std::ios::binary);f.write(reinterpret_cast<const char*>(b.data()),b.size());if(!f)throw std::runtime_error("fixture write");}
}
