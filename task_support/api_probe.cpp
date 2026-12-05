#include "elf_parser.hpp"
#include "tls_audit.hpp"
#include "task_support/fixture.hpp"
#include <cassert>
#include <iostream>
int main(){
 std::string path=".task-build/tls-normal.elf";fixture::save(path,fixture::tls());elf_parser::Elf_parser image(path);
 using namespace elf_parser;
 std::vector<TlsInput> inputs{{"one",&image,7,true,-64}};
 std::vector<TlsBinding> bindings{{"one",3,1,"one",3,1}};
 auto report=audit_tls(inputs,bindings);assert(report.diagnostics.empty());assert(report.accesses.size()==2);
 assert(report.accesses[0].model=="GD"&&report.accesses[1].model=="IE");
 for(const auto& r:report.accesses){assert(r.provider=="one"&&r.module_id==7&&r.tls_offset==10&&r.has_tp_offset&&r.tp_offset==-54);}
 assert(report.accesses[0].target==0x5000&&report.accesses[1].target==0x5010);
 assert(image.get_symbols()[1].symbol_value==8&&image.get_relocations().size()==3);
 std::string mixed=".task-build/tls-mixed.elf",provider=".task-build/tls-provider.elf";
 fixture::save(mixed,fixture::tls(true));fixture::save(provider,fixture::tls(false,true));Elf_parser a(mixed),b(provider);
 inputs={{"one",&a,7,true,-64},{"two",&b,9,true,-128}};
 bindings={{"one",3,1,"one",3,1},{"one",3,2,"two",3,1}};
 report=audit_tls(inputs,bindings);assert(report.diagnostics.size()==1);
 assert(report.diagnostics[0].code=="mixed-provider"&&report.diagnostics[0].module=="one"&&report.diagnostics[0].section==4&&report.diagnostics[0].index==0);
 assert(report.accesses.size()==1&&report.accesses[0].model=="IE"&&report.accesses[0].tp_offset==-54);
 std::cout<<"TLS_API_PROBE_OK module=7 offset=10 tp=-54 mixed_provider_rejected\n";
}
