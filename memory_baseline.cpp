#include <cstddef>
#include <cstdlib>
#include <new>
#include <cstdio>
static bool track=false;static std::size_t live=0,peak=0;
struct alignas(std::max_align_t) allocation_header {std::size_t size;bool tracked;};
void *operator new(std::size_t n){allocation_header*h=(allocation_header*)std::malloc(sizeof(*h)+(n?n:1));if(!h)throw std::bad_alloc();h->size=n;h->tracked=track;if(track){live+=n;if(live>peak)peak=live;}return h+1;}
void operator delete(void*p) noexcept {if(!p)return;allocation_header*h=(allocation_header*)p-1;if(h->tracked)live-=h->size;std::free(h);}
void *operator new[](std::size_t n){return ::operator new(n);}void operator delete[](void*p) noexcept {::operator delete(p);}
#define CANVAS_ITY_IMPLEMENTATION
#include "src/canvas_ity.hpp"
using namespace canvas_ity;
int main(){canvas c(256,8192);c.set_color(fill_style,1,0.25f,0,1);c.set_shadow_color(0,0,0,0.8f);c.set_shadow_blur(6);c.shadow_offset_x=2.25f;c.shadow_offset_y=3.5f;
 c.begin_path();c.move_to(24.25f,8.25f);c.line_to(228.75f,8.25f);c.line_to(228.75f,8183.75f);c.line_to(24.25f,8183.75f);c.close_path();
 track=true;c.fill();track=false;
 if(peak<=4*1024*1024){std::fprintf(stderr,"expected original full-height shadow allocation, peak=%zu\n",peak);return 1;}
 unsigned char px[4];c.get_image_data(px,1,1,4,128,4096);if(px[3]!=255)return 2;
 std::printf("CANVAS_ORIGINAL_MEMORY peak=%zu limit=4194304 interior_alpha=%u\n",peak,(unsigned)px[3]);return 0;}
