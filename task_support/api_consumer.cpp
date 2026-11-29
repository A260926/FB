#include <coffi/coffi.hpp>
#include <coffi/unwind_rewrite.hpp>
#include "fixture.hpp"
#include <stdexcept>
int main() {
    auto bytes=fixture::image();auto input=fixture::stream(bytes);COFFI::coffi pe;
    if(!pe.load(input))return 1;
    std::vector<COFFI::FunctionLayout> layout={
        {{0x1000,0x1020,0x3000},0x1000,0x1020,{{0,0},{1,1},{5,5}}},
        {{0x1040,0x1060,0x3000},0x1040,0x1060,{{0,0},{1,1},{5,5}}}
    };
    auto result=COFFI::plan_unwind_rewrite(pe,layout,0x5000);
    if(result.pdata.size()!=24 || result.xdata.empty() || result.bindings.size()!=2)return 2;
    if(result.bindings[0].output.begin!=0x1000 || result.bindings[0].output.unwind<0x5000)return 3;
    return 0;
}
