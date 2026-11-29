#include "imgui.h"
#include "imgui_internal.h"
#include <cassert>
#include <cstdio>
int main() {
    auto* ctx=ImGui::CreateContext();
    {
    ImDrawList draw(ImGui::GetDrawListSharedData());
    draw._ResetForNewFrame();
    draw.PushClipRect(ImVec2(2,3),ImVec2(50,51));
    draw.AddRectFilled(ImVec2(3,4),ImVec2(20,21),IM_COL32(80,160,255,255));
    int count=0;
    for (const auto& cmd:draw.CmdBuffer) {
        if (!cmd.ElemCount) continue;
        assert(cmd.ClipRect.x==2 && cmd.ClipRect.y==3);
        count+=cmd.ElemCount;
    }
    assert(count>=6 && count%3==0 && count==draw.IdxBuffer.Size);
    std::printf("clip=2,3 indices=%d\n",count);
    draw.PopClipRect();
    }
    ImGui::DestroyContext(ctx);
}
