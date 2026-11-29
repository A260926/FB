#include "analysis/fence_audit.h"
#include "fixtures/patch_image.h"
#include <cassert>
#include <vector>
#include <cstdio>
int main(){
 uint8_t a[32],b[32];fixture_patch_image(a,0);fixture_patch_image(b,1);
 std::vector<uint8_t> bad(a,a+32),good(b,b+32);const auto before=bad;
 auto h=rvaudit::analyze(bad,0x1000,0,10000);
 assert(h.status==rvaudit::Status::Hazard&&h.fetch_offset==24&&h.store_offset==12&&h.byte_offset==24);
 assert(h.instruction_byte==0x13&&h.data_byte==1);
 assert((h.path==std::vector<size_t>{0,4,8,12,16,20,24}));assert(bad==before);
 auto c=rvaudit::analyze(good,0x1000,0,10000);assert(c.status==rvaudit::Status::Clean);
 puts("COHERENCE_API_OK hazard=24 store=12 synchronized=Clean");return 0;
}
