#include "analysis/return_slots.h"
#include <cstdio>
int main(){const std::uint8_t code[]={0xc3};auto r=stackaudit::analyze(code,sizeof code,0);if(r.status!=stackaudit::Status::Safe||r.reason!=stackaudit::Reason::None||r.states==0)return 31;puts("RETURN_API_OK root_ret=safe");}
