#include "task_support/frame.h"
#include <cassert>
#include <cstdio>
int main() {
    TaskApp app;
    float own_width = 0, two_width = 0, first_height = 0, second_height = 0;
    int columns = 0;
    for (int frame = 0; frame < 2; ++frame) app.frame([&] {
        const ImGuiTableFlags flags = ImGuiTableFlags_Borders | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoSavedSettings;
        bool open = ImGui::BeginTable("plain", 3, flags, ImVec2(340, 0));
        assert(open);
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthFixed, 100);
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthFixed, 100);
        ImGui::TableSetupColumn("Detail", ImGuiTableColumnFlags_WidthFixed, 100);
        ImGui::TableNextRow();
        assert(ImGui::TableSetColumnIndex(0));
        ImGuiTable* table = ImGui::GetCurrentTable();
        columns = table->ColumnsEnabledCount;
        own_width = ImGui::GetContentRegionAvail().x;
        two_width = table->Columns[1].WorkMaxX - table->Columns[0].WorkMinX;
        assert(own_width > 50 && own_width < 120);
        assert(two_width > own_width + 50);
        assert(table->InnerWindow->ClipRect.Max.x <= table->Columns[0].MaxX + 1);
        ImGui::Button("Edit", ImVec2(60, 20));
        assert(ImGui::GetItemRectSize().x == 60);
        ImGui::TableNextColumn();
        assert(ImGui::TableGetColumnIndex() == 1);
        ImGui::TextUnformatted("normal");
        ImGui::TableNextColumn();
        ImGui::Dummy(ImVec2(40, 20));
        float first_start = table->RowPosY1;
        ImGui::TableNextRow();
        first_height = table->RowPosY1 - first_start;
        assert(ImGui::TableSetColumnIndex(0));
        ImGui::Dummy(ImVec2(40, 36));
        float second_start = table->RowPosY1;
        ImGui::TableNextRow();
        second_height = table->RowPosY1 - second_start;
        ImGui::EndTable();
    });
    const ImDrawData* draw = ImGui::GetDrawData();
    assert(columns == 3 && first_height >= 20 && second_height >= 36 && second_height > first_height);
    assert(draw && draw->TotalVtxCount > 0 && draw->TotalIdxCount > 0);
    std::printf("TABLE columns=%d own_width=%.1f two_width=%.1f\n", columns, own_width, two_width);
    std::printf("ROWS first=%.1f second=%.1f\n", first_height, second_height);
    std::printf("DRAW vertices=%d indices=%d\n", draw->TotalVtxCount, draw->TotalIdxCount);
}
