// Tests for ImGui::TableSetColumnSpan(): merging adjacent enabled columns into a single body-row cell.
// Runs headless ImGui frames (task_support/frame.h) and verifies cell geometry, widget interaction
// through real IO events, and the final draw data (background colors and border lines).
#include "task_support/check.h"
#include "task_support/frame.h"
#include <cstring>
#include <initializer_list>

namespace {

// Replay TableSetColumnDisplayOrder() calls so columns end up in the given storage-index display order.
void set_display_order(ImGuiTable* table, std::initializer_list<int> order)
{
    int dst_order = 0;
    for (int column_n : order)
        ImGui::TableSetColumnDisplayOrder(table, column_n, dst_order++);
}

// Collect every vertex using an exact color from the last rendered frame.
void collect_vertices(ImU32 col, ImVector<ImVec2>& out)
{
    out.clear();
    const ImDrawData* draw_data = ImGui::GetDrawData();
    if (draw_data == nullptr)
        return;
    for (int n = 0; n < draw_data->CmdListsCount; n++)
    {
        const ImDrawList* draw_list = draw_data->CmdLists[n];
        for (int i = 0; i < draw_list->VtxBuffer.Size; i++)
            if (draw_list->VtxBuffer[i].col == col)
                out.push_back(draw_list->VtxBuffer[i].pos);
    }
}

// Test whether a line drawn at 'fixed' (x when vertical, y otherwise) covers 'probe' along its extent.
// Lines are rasterized as thin rects, so each drawn segment contributes vertices at both endpoints;
// pairing the sorted endpoints reconstructs the drawn segments.
bool line_covers(const ImVector<ImVec2>& pts, bool vertical, float fixed, float probe)
{
    float vals[128];
    int count = 0;
    for (int i = 0; i < pts.Size && count < 128; i++)
    {
        const float f = vertical ? pts[i].x : pts[i].y;
        const float v = vertical ? pts[i].y : pts[i].x;
        if (ImFabs(f - fixed) > 0.75f)
            continue;
        bool dup = false;
        for (int k = 0; k < count; k++)
            if (ImFabs(vals[k] - v) < 0.25f)
            {
                dup = true;
                break;
            }
        if (!dup)
            vals[count++] = v;
    }
    for (int i = 1; i < count; i++) // insertion sort
    {
        const float key = vals[i];
        int j = i - 1;
        for (; j >= 0 && vals[j] > key; j--)
            vals[j + 1] = vals[j];
        vals[j + 1] = key;
    }
    for (int i = 0; i + 1 < count; i += 2)
        if (probe >= vals[i] - 0.3f && probe <= vals[i + 1] + 0.3f)
            return true;
    return false;
}

ImRect vertices_bounds(const ImVector<ImVec2>& pts)
{
    ImRect r(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX);
    for (int i = 0; i < pts.Size; i++)
        r.Add(pts[i]);
    return r;
}

bool near_eq(float a, float b, float eps = 0.51f)
{
    return ImFabs(a - b) <= eps;
}

const ImGuiTableFlags SPAN_FLAGS = ImGuiTableFlags_Borders | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoSavedSettings;

//-------------------------------------------------------------------------
// geometry
//-------------------------------------------------------------------------

// Merged cell metrics: content region, work rect, clip rect, widget layout past the first column,
// row heights with multi-line merged content, and a plain 3-column table as control.
int test_geometry_merged_cell_metrics()
{
    TaskApp app;
    ImGuiTable* tbl = nullptr;
    bool span_ret = false, next_ret = false;
    int next_index = -1;
    float span_avail = 0.0f, span_work_max = 0.0f, span_clip_max = 0.0f;
    float col_c_avail = 0.0f, col_c_work_max = 0.0f, col_c_clip_max = 0.0f;
    ImVec2 reset_min(0, 0), reset_max(0, 0);
    float row0_y1 = 0.0f, row1_y1 = 0.0f, row2_y1 = 0.0f, row2_y2 = 0.0f;
    float plain_avail0 = 0.0f, plain_avail1 = 0.0f;
    float col0_work_max = 0.0f, col1_work_max = 0.0f, col0_work_min = 0.0f;
    float col2_work_max = 0.0f, col2_clip_max = 0.0f, col1_clip_max = 0.0f;
    float content_max0 = 0.0f, item_width0 = 0.0f;
    for (int f = 0; f < 2; f++)
    {
        app.frame([&] {
            ImGui::BeginTable("span_t", 3, SPAN_FLAGS, ImVec2(340, 0));
            ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            ImGui::TableSetupColumn("Detail", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            tbl = ImGui::GetCurrentTable();

            // Row 0: merged cell over columns 0+1, with content flowing past the first column
            ImGui::TableNextRow();
            row0_y1 = tbl->RowPosY1;
            span_ret = ImGui::TableSetColumnSpan(0, 2);
            span_avail = ImGui::GetContentRegionAvail().x;
            span_work_max = ImGui::GetCurrentWindow()->WorkRect.Max.x;
            span_clip_max = ImGui::GetCurrentWindow()->ClipRect.Max.x;
            ImGui::Button("Edit", ImVec2(80, 20));
            ImGui::SameLine();
            ImGui::Button("Reset", ImVec2(80, 20));
            reset_min = ImGui::GetItemRectMin();
            reset_max = ImGui::GetItemRectMax();
            next_ret = ImGui::TableNextColumn();
            next_index = ImGui::TableGetColumnIndex();
            col_c_avail = ImGui::GetContentRegionAvail().x;
            col_c_work_max = ImGui::GetCurrentWindow()->WorkRect.Max.x;
            col_c_clip_max = ImGui::GetCurrentWindow()->ClipRect.Max.x;
            ImGui::TextUnformatted("normal");

            // Row 1: merged cell with multi-line content (taller row)
            ImGui::TableNextRow();
            row1_y1 = tbl->RowPosY1;
            ImGui::TableSetColumnSpan(0, 2);
            ImGui::TextUnformatted("line1\nline2\nline3");
            ImGui::TableNextColumn();
            ImGui::Dummy(ImVec2(10, 10));

            // Row 2: regular cells
            ImGui::TableNextRow();
            row2_y1 = tbl->RowPosY1;
            for (int c = 0; c < 3; c++)
            {
                ImGui::TableSetColumnIndex(c);
                ImGui::Dummy(ImVec2(10, 20));
            }
            ImGui::EndTable();
            row2_y2 = tbl->RowPosY2;
            col0_work_min = tbl->Columns[0].WorkMinX;
            col0_work_max = tbl->Columns[0].WorkMaxX;
            col1_work_max = tbl->Columns[1].WorkMaxX;
            col1_clip_max = tbl->Columns[1].ClipRect.Max.x;
            col2_work_max = tbl->Columns[2].WorkMaxX;
            col2_clip_max = tbl->Columns[2].ClipRect.Max.x;
            content_max0 = tbl->Columns[0].ContentMaxXUnfrozen;
            item_width0 = tbl->Columns[0].ItemWidth;

            // Control: plain 3-column table without spans
            ImGui::BeginTable("plain_t", 3, SPAN_FLAGS, ImVec2(340, 0));
            ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            ImGui::TableSetupColumn("Detail", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            plain_avail0 = ImGui::GetContentRegionAvail().x;
            ImGui::TableNextColumn();
            plain_avail1 = ImGui::GetContentRegionAvail().x;
            ImGui::Dummy(ImVec2(10, 20));
            ImGui::EndTable();
        });
    }
    const float span_width = col1_work_max - col0_work_min;
    TASK_CHECK(span_ret);
    TASK_CHECK(near_eq(span_avail, span_width, 0.01f));            // content region covers the whole merged range
    TASK_CHECK(span_work_max == col1_work_max);                    // work rect extends to the last merged column
    TASK_CHECK(span_clip_max == col1_clip_max);                    // clip rect extends to the last merged column
    TASK_CHECK(reset_min.x < col0_work_max);                       // first button starts inside column 0
    TASK_CHECK(reset_max.x > col0_work_max);                       // second button flows past the first column
    TASK_CHECK(next_ret);
    TASK_CHECK(next_index == 2);                                   // TableNextColumn() lands right of the merged range
    TASK_CHECK(near_eq(col_c_avail, plain_avail1, 0.01f));         // back to a single column width
    TASK_CHECK(col_c_work_max == col2_work_max);
    TASK_CHECK(col_c_clip_max == col2_clip_max);
    TASK_CHECK(span_avail > plain_avail0 + 50.0f);                 // merged region is wider than one plain column
    const float row0_h = row1_y1 - row0_y1;
    const float row1_h = row2_y1 - row1_y1;
    const float row2_h = row2_y2 - row2_y1;
    TASK_CHECK(near_eq(row0_h, 24.0f, 1.0f));                      // 20px button + vertical padding
    TASK_CHECK(row1_h > row0_h + 10.0f);                           // multi-line merged content grows its row
    TASK_CHECK(near_eq(row2_h, 24.0f, 1.0f));                      // adjacent row keeps its own height
    TASK_CHECK(content_max0 <= col0_work_max + 0.01f);             // merged content width not attributed to column 0
    TASK_CHECK(item_width0 < 100.0f);                              // column 0 keeps its own item width
    return 0;
}

// Merged ranges follow the current enabled display order: reordering and hiding columns between
// frames changes which columns are merged, and the merged region tracks the current layout.
int test_geometry_reorder_and_hidden_columns()
{
    TaskApp app;
    const ImGuiTableFlags flags = SPAN_FLAGS | ImGuiTableFlags_Reorderable | ImGuiTableFlags_Hideable | ImGuiTableFlags_Resizable;
    ImGuiTable* tbl = nullptr;
    bool f1_span = false, f1_fail_hidden = true, f1_fail_range = true;
    int f1_next = -1, f1_index_after_fail = -1;
    float f1_wmin = 0.0f, f1_wmax = 0.0f, f1_wmax_after_fail = 0.0f;
    float f1_exp_min = 0.0f, f1_exp_max = 0.0f, f1_d_wmax = 0.0f;
    bool f2_span = false;
    int f2_next = -1;
    float f2_wmin = 0.0f, f2_wmax = 0.0f, f2_exp_min = 0.0f, f2_exp_max = 0.0f, f2_c_width = 0.0f;
    for (int f = 0; f < 3; f++)
    {
        app.frame([&] {
            ImGui::BeginTable("reorder_t", 4, flags, ImVec2(500, 0));
            ImGui::TableSetupColumn("A", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            ImGui::TableSetupColumn("B", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            ImGui::TableSetupColumn("C", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            ImGui::TableSetupColumn("D", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            tbl = ImGui::GetCurrentTable();
            ImGui::TableSetColumnEnabled(1, false); // hide B
            if (f == 1)
                set_display_order(tbl, {2, 0, 1, 3}); // display order: C, A, B, D
            if (f == 2)
            {
                set_display_order(tbl, {3, 2, 0, 1}); // display order: D, C, A, B
                ImGui::TableSetColumnWidth(2, 140.0f); // widen C
            }
            ImGui::TableNextRow();
            if (f == 1)
            {
                f1_span = ImGui::TableSetColumnSpan(2, 2); // merges C + A (B is hidden)
                f1_exp_min = tbl->Columns[2].WorkMinX;
                f1_exp_max = tbl->Columns[0].WorkMaxX;
                f1_wmin = ImGui::GetCurrentWindow()->WorkRect.Min.x;
                f1_wmax = ImGui::GetCurrentWindow()->WorkRect.Max.x;
                ImGui::Dummy(ImVec2(10, 20));
                ImGui::TableNextColumn();
                f1_next = ImGui::TableGetColumnIndex();
                f1_d_wmax = tbl->Columns[3].WorkMaxX;
                // Failed requests must not disturb the current cell
                f1_fail_hidden = ImGui::TableSetColumnSpan(1, 2); // B is hidden
                f1_fail_range = ImGui::TableSetColumnSpan(3, 2);  // D is the last enabled column
                f1_index_after_fail = ImGui::TableGetColumnIndex();
                f1_wmax_after_fail = ImGui::GetCurrentWindow()->WorkRect.Max.x;
                ImGui::Dummy(ImVec2(10, 20));
            }
            else if (f == 2)
            {
                f2_span = ImGui::TableSetColumnSpan(3, 2); // merges D + C
                f2_exp_min = tbl->Columns[3].WorkMinX;
                f2_exp_max = tbl->Columns[2].WorkMaxX;
                f2_wmin = ImGui::GetCurrentWindow()->WorkRect.Min.x;
                f2_wmax = ImGui::GetCurrentWindow()->WorkRect.Max.x;
                ImGui::Dummy(ImVec2(10, 20));
                ImGui::TableNextColumn();
                f2_next = ImGui::TableGetColumnIndex();
                ImGui::Dummy(ImVec2(10, 20));
            }
            else
            {
                ImGui::TableSetColumnIndex(0);
                ImGui::Dummy(ImVec2(10, 20));
            }
            ImGui::EndTable();
            if (f == 2)
                f2_c_width = tbl->Columns[2].WidthGiven;
        });
    }
    // Frame 1: display order C, A, B(hidden), D -> span from C covers C + A, D stays independent
    TASK_CHECK(f1_span);
    TASK_CHECK(f1_wmin == f1_exp_min);
    TASK_CHECK(f1_wmax == f1_exp_max);
    TASK_CHECK(f1_next == 3); // next enabled column after the merged range is D
    TASK_CHECK(!f1_fail_hidden); // hidden start column rejected
    TASK_CHECK(!f1_fail_range);  // not enough enabled columns rejected
    TASK_CHECK(f1_index_after_fail == 3); // current cell untouched by failed calls
    TASK_CHECK(f1_wmax_after_fail == f1_d_wmax);
    // Frame 2: display order D, C, A, B(hidden) with a widened C -> merged range follows the new layout
    TASK_CHECK(f2_span);
    TASK_CHECK(f2_wmin == f2_exp_min);
    TASK_CHECK(f2_wmax == f2_exp_max);
    TASK_CHECK(f2_next == 0); // next enabled column after D + C is A
    TASK_CHECK(near_eq(f2_c_width, 140.0f, 0.51f));
    TASK_CHECK(near_eq(f2_wmax - f2_wmin, f2_exp_max - f2_exp_min, 0.01f));
    return 0;
}

// Merged cells work with stretch-weight columns too: the merged region uses the widths
// distributed by the current layout.
int test_geometry_stretch_columns()
{
    TaskApp app;
    const ImGuiTableFlags flags = ImGuiTableFlags_Borders | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings;
    ImGuiTable* tbl = nullptr;
    bool span_ret = false;
    int next_index = -1;
    float span_avail = 0.0f, span_wmin = 0.0f, span_wmax = 0.0f;
    float exp_wmin = 0.0f, exp_wmax = 0.0f, col0_avail = 0.0f;
    app.frame([&] {
        ImGui::BeginTable("stretch_t", 3, flags, ImVec2(340, 0));
        ImGui::TableSetupColumn("A", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("B", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("C", ImGuiTableColumnFlags_WidthStretch, 2.0f);
        tbl = ImGui::GetCurrentTable();
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        col0_avail = ImGui::GetContentRegionAvail().x;
        ImGui::Dummy(ImVec2(10, 20));
        span_ret = ImGui::TableSetColumnSpan(1, 2); // merges B + C
        exp_wmin = tbl->Columns[1].WorkMinX;
        exp_wmax = tbl->Columns[2].WorkMaxX;
        span_wmin = ImGui::GetCurrentWindow()->WorkRect.Min.x;
        span_wmax = ImGui::GetCurrentWindow()->WorkRect.Max.x;
        span_avail = ImGui::GetContentRegionAvail().x;
        ImGui::Dummy(ImVec2(10, 20));
        ImGui::TableNextColumn(); // wraps into a new row (merged range reached the last column)
        next_index = ImGui::TableGetColumnIndex();
        ImGui::Dummy(ImVec2(10, 20));
        ImGui::EndTable();
    });
    TASK_CHECK(span_ret);
    TASK_CHECK(span_wmin == exp_wmin);
    TASK_CHECK(span_wmax == exp_wmax);
    TASK_CHECK(near_eq(span_avail, exp_wmax - exp_wmin, 0.01f));
    TASK_CHECK(span_avail > col0_avail + 50.0f); // merged B + C is wider than a single stretch column
    TASK_CHECK(next_index == 0); // new row, regular traversal resumes
    return 0;
}

// Two non-overlapping merged cells in the same row.
int test_geometry_two_spans_one_row()
{
    TaskApp app;
    ImGuiTable* tbl = nullptr;
    bool span1_ret = false, span2_ret = false;
    int next1 = -1, next2 = -1;
    float s1_min = 0.0f, s1_max = 0.0f, s2_min = 0.0f, s2_max = 0.0f;
    float a_wmin = 0.0f, b_wmax = 0.0f, c_wmin = 0.0f, d_wmax = 0.0f, e_avail = 0.0f;
    app.frame([&] {
        ImGui::BeginTable("two_spans_t", 5, SPAN_FLAGS, ImVec2(560, 0));
        ImGui::TableSetupColumn("A", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        ImGui::TableSetupColumn("B", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        ImGui::TableSetupColumn("C", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        ImGui::TableSetupColumn("D", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        ImGui::TableSetupColumn("E", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        tbl = ImGui::GetCurrentTable();
        ImGui::TableNextRow();
        span1_ret = ImGui::TableSetColumnSpan(0, 2); // A + B
        s1_min = ImGui::GetCurrentWindow()->WorkRect.Min.x;
        s1_max = ImGui::GetCurrentWindow()->WorkRect.Max.x;
        ImGui::Dummy(ImVec2(10, 20));
        ImGui::TableNextColumn();
        next1 = ImGui::TableGetColumnIndex();
        span2_ret = ImGui::TableSetColumnSpan(2, 2); // C + D
        s2_min = ImGui::GetCurrentWindow()->WorkRect.Min.x;
        s2_max = ImGui::GetCurrentWindow()->WorkRect.Max.x;
        ImGui::Dummy(ImVec2(10, 20));
        ImGui::TableNextColumn();
        next2 = ImGui::TableGetColumnIndex();
        e_avail = ImGui::GetContentRegionAvail().x;
        ImGui::Dummy(ImVec2(10, 20));
        ImGui::EndTable();
        a_wmin = tbl->Columns[0].WorkMinX;
        b_wmax = tbl->Columns[1].WorkMaxX;
        c_wmin = tbl->Columns[2].WorkMinX;
        d_wmax = tbl->Columns[3].WorkMaxX;
    });
    TASK_CHECK(span1_ret);
    TASK_CHECK(s1_min == a_wmin);
    TASK_CHECK(s1_max == b_wmax);
    TASK_CHECK(next1 == 2); // lands on C, right of the first merged range
    TASK_CHECK(span2_ret);
    TASK_CHECK(s2_min == c_wmin);
    TASK_CHECK(s2_max == d_wmax);
    TASK_CHECK(next2 == 4); // lands on E, right of the second merged range
    TASK_CHECK(near_eq(e_avail, 100.0f, 1.0f)); // single column again
    TASK_CHECK(s2_min > s1_max); // the two merged ranges don't overlap
    return 0;
}

//-------------------------------------------------------------------------
// interaction
//-------------------------------------------------------------------------

// A button straddling the boundary between the merged columns can be hovered and clicked
// with real IO mouse events, including past the first column's own extent.
int test_interaction_button_hover_click()
{
    TaskApp app;
    ImGuiTable* tbl = nullptr;
    ImVec2 reset_min(0, 0), reset_max(0, 0), reset_center(0, 0);
    float col0_work_max = 0.0f;
    bool hovered = false;
    int clicks = 0;
    for (int f = 0; f < 4; f++)
    {
        ImGuiIO& io = ImGui::GetIO();
        if (f >= 1)
            io.AddMousePosEvent(reset_center.x, reset_center.y);
        if (f == 2)
            io.AddMouseButtonEvent(0, true);
        if (f == 3)
            io.AddMouseButtonEvent(0, false);
        app.frame([&] {
            ImGui::BeginTable("click_t", 3, SPAN_FLAGS, ImVec2(340, 0));
            ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            ImGui::TableSetupColumn("Detail", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            tbl = ImGui::GetCurrentTable();
            ImGui::TableNextRow();
            ImGui::TableSetColumnSpan(0, 2);
            ImGui::Button("Edit", ImVec2(80, 20));
            ImGui::SameLine();
            if (ImGui::Button("Reset", ImVec2(80, 20)))
                clicks++;
            reset_min = ImGui::GetItemRectMin();
            reset_max = ImGui::GetItemRectMax();
            reset_center = ImVec2((reset_min.x + reset_max.x) * 0.5f, (reset_min.y + reset_max.y) * 0.5f);
            hovered = ImGui::IsItemHovered();
            col0_work_max = tbl->Columns[0].WorkMaxX;
            ImGui::TableNextColumn();
            ImGui::TextUnformatted("normal");
            ImGui::EndTable();
        });
    }
    TASK_CHECK(reset_min.x < col0_work_max);
    TASK_CHECK(reset_max.x > col0_work_max);    // the button straddles the column boundary
    TASK_CHECK(reset_center.x > col0_work_max); // interaction point is beyond the first column
    TASK_CHECK(hovered);                        // hover is tracked across the whole merged cell
    TASK_CHECK(clicks == 1);                    // click registered
    return 0;
}

// An InputText fills the merged cell width and can be focused by clicking past the first
// column's extent, then edited with real keyboard input events.
int test_interaction_input_text_edit()
{
    TaskApp app;
    ImGuiTable* tbl = nullptr;
    char buf[64] = "";
    ImVec2 frame_min(0, 0), frame_max(0, 0), click_pos(0, 0);
    float col0_work_max = 0.0f, item_w = 0.0f, merged_w = 0.0f;
    bool active = false;
    for (int f = 0; f < 6; f++)
    {
        ImGuiIO& io = ImGui::GetIO();
        if (f >= 1)
            io.AddMousePosEvent(click_pos.x, click_pos.y);
        if (f == 2)
            io.AddMouseButtonEvent(0, true);
        if (f == 3)
            io.AddMouseButtonEvent(0, false);
        if (f == 4)
            io.AddInputCharactersUTF8("Hi");
        if (f == 5)
            io.AddKeyEvent(ImGuiKey_Backspace, true);
        app.frame([&] {
            ImGui::BeginTable("input_t", 3, SPAN_FLAGS, ImVec2(340, 0));
            ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            ImGui::TableSetupColumn("Detail", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            tbl = ImGui::GetCurrentTable();
            ImGui::TableNextRow();
            ImGui::TableSetColumnSpan(0, 2);
            ImGui::InputText("##value", buf, sizeof(buf));
            item_w = ImGui::GetItemRectSize().x;
            frame_min = ImGui::GetItemRectMin();
            frame_max = ImGui::GetItemRectMax();
            click_pos = ImVec2(frame_max.x - 10.0f, (frame_min.y + frame_max.y) * 0.5f);
            active = ImGui::IsItemActive();
            col0_work_max = tbl->Columns[0].WorkMaxX;
            merged_w = tbl->Columns[1].WorkMaxX - tbl->Columns[0].WorkMinX;
            ImGui::TableNextColumn();
            ImGui::TextUnformatted("unit");
            ImGui::EndTable();
        });
        if (f == 5)
            io.AddKeyEvent(ImGuiKey_Backspace, false);
    }
    TASK_CHECK(near_eq(item_w, merged_w, 1.0f)); // input frame spans the whole merged width
    TASK_CHECK(frame_max.x > col0_work_max);
    TASK_CHECK(click_pos.x > col0_work_max);     // click lands beyond the first column
    TASK_CHECK(active);                          // InputText activated by the click
    TASK_CHECK(std::strcmp(buf, "H") == 0);      // "Hi" typed, then Backspace erased one char
    return 0;
}

//-------------------------------------------------------------------------
// borders
//-------------------------------------------------------------------------

// The inner vertical border between merged columns disappears only across the merged row;
// other rows, horizontal row borders and the outer border are unaffected.
int test_borders_inner_v_gap_and_row_borders()
{
    TaskApp app;
    const ImU32 light_col = IM_COL32(17, 230, 41, 255);
    const ImU32 strong_col = IM_COL32(230, 17, 140, 255);
    ImGuiTable* tbl = nullptr;
    float row_y[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    float bound_ab = 0.0f, bound_bc = 0.0f, border_x1 = 0.0f, border_x2 = 0.0f, outer_x1 = 0.0f, outer_x2 = 0.0f;
    app.frame([&] {
        ImGui::PushStyleColor(ImGuiCol_TableBorderLight, light_col);
        ImGui::PushStyleColor(ImGuiCol_TableBorderStrong, strong_col);
        ImGui::BeginTable("border_t", 3, SPAN_FLAGS, ImVec2(340, 0));
        ImGui::TableSetupColumn("A", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        ImGui::TableSetupColumn("B", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        ImGui::TableSetupColumn("C", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        tbl = ImGui::GetCurrentTable();
        ImGui::TableNextRow(); // row 0: regular cells
        row_y[0] = tbl->RowPosY1;
        for (int c = 0; c < 3; c++)
        {
            ImGui::TableSetColumnIndex(c);
            ImGui::Dummy(ImVec2(10, 20));
        }
        ImGui::TableNextRow(); // row 1: merged cell over A + B
        row_y[1] = tbl->RowPosY1;
        ImGui::TableSetColumnSpan(0, 2);
        ImGui::Dummy(ImVec2(10, 20));
        ImGui::TableNextColumn();
        ImGui::Dummy(ImVec2(10, 20));
        ImGui::TableNextRow(); // row 2: regular cells
        row_y[2] = tbl->RowPosY1;
        for (int c = 0; c < 3; c++)
        {
            ImGui::TableSetColumnIndex(c);
            ImGui::Dummy(ImVec2(10, 20));
        }
        ImGui::EndTable();
        ImGui::PopStyleColor(2);
        row_y[3] = tbl->RowPosY2;
        bound_ab = tbl->Columns[0].MaxX;
        bound_bc = tbl->Columns[1].MaxX;
        border_x1 = tbl->BorderX1;
        border_x2 = tbl->BorderX2;
        outer_x1 = tbl->OuterRect.Min.x;
        outer_x2 = tbl->OuterRect.Max.x;
    });
    ImVector<ImVec2> light, strong;
    collect_vertices(light_col, light);
    collect_vertices(strong_col, strong);
    const float mid0 = (row_y[0] + row_y[1]) * 0.5f;
    const float mid1 = (row_y[1] + row_y[2]) * 0.5f;
    const float mid2 = (row_y[2] + row_y[3]) * 0.5f;
    // A|B boundary: the vertical line is hidden across the merged row only
    TASK_CHECK(line_covers(light, true, bound_ab, mid0));
    TASK_CHECK(!line_covers(light, true, bound_ab, mid1));
    TASK_CHECK(line_covers(light, true, bound_ab, mid2));
    // B|C boundary: the vertical line runs through every row
    TASK_CHECK(line_covers(light, true, bound_bc, mid0));
    TASK_CHECK(line_covers(light, true, bound_bc, mid1));
    TASK_CHECK(line_covers(light, true, bound_bc, mid2));
    // Horizontal row borders keep spanning the full table width, across the merged cell too
    TASK_CHECK(line_covers(light, false, row_y[1], (bound_ab + bound_bc) * 0.5f));
    TASK_CHECK(line_covers(light, false, row_y[2], (bound_ab + bound_bc) * 0.5f));
    TASK_CHECK(line_covers(light, false, row_y[1], border_x1 + 2.0f));
    TASK_CHECK(line_covers(light, false, row_y[2], border_x2 - 2.0f));
    // Outer border is uninterrupted alongside the merged row
    TASK_CHECK(line_covers(strong, true, outer_x1, mid1));
    TASK_CHECK(line_covers(strong, true, outer_x2, mid1));
    return 0;
}

// A cell background color submitted inside a merged cell covers the whole merged range.
int test_borders_cell_bg_covers_span()
{
    TaskApp app;
    const ImU32 cell_bg = IM_COL32(3, 190, 220, 255);
    const ImU32 cell_bg2 = IM_COL32(240, 190, 3, 255);
    ImGuiTable* tbl = nullptr;
    float row0_y1 = 0.0f, row1_y1 = 0.0f;
    float col0_minx = 0.0f, col1_maxx = 0.0f, col2_minx = 0.0f, col2_maxx = 0.0f;
    app.frame([&] {
        ImGui::BeginTable("bg_t", 3, SPAN_FLAGS, ImVec2(340, 0));
        ImGui::TableSetupColumn("A", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        ImGui::TableSetupColumn("B", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        ImGui::TableSetupColumn("C", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        tbl = ImGui::GetCurrentTable();
        ImGui::TableNextRow();
        row0_y1 = tbl->RowPosY1;
        ImGui::TableSetColumnSpan(0, 2);
        ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, cell_bg);
        ImGui::Dummy(ImVec2(10, 20));
        ImGui::TableNextColumn(); // column C: regular cell with its own background
        ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, cell_bg2);
        ImGui::Dummy(ImVec2(10, 20));
        ImGui::TableNextRow();
        row1_y1 = tbl->RowPosY1;
        for (int c = 0; c < 3; c++)
        {
            ImGui::TableSetColumnIndex(c);
            ImGui::Dummy(ImVec2(10, 20));
        }
        ImGui::EndTable();
        col0_minx = tbl->Columns[0].MinX;
        col1_maxx = tbl->Columns[1].MaxX;
        col2_minx = tbl->Columns[2].MinX;
        col2_maxx = tbl->Columns[2].MaxX;
    });
    ImVector<ImVec2> merged_pts, normal_pts;
    collect_vertices(cell_bg, merged_pts);
    collect_vertices(cell_bg2, normal_pts);
    TASK_CHECK(merged_pts.Size >= 4);
    TASK_CHECK(normal_pts.Size >= 4);
    ImRect merged_bb = vertices_bounds(merged_pts);
    ImRect normal_bb = vertices_bounds(normal_pts);
    // Merged cell background covers both columns (min edges are inset by the 1px outer border clip)
    TASK_CHECK(near_eq(merged_bb.Min.x, col0_minx, 1.1f));
    TASK_CHECK(near_eq(merged_bb.Max.x, col1_maxx, 1.1f));
    TASK_CHECK(near_eq(merged_bb.Min.y, row0_y1, 1.1f));
    TASK_CHECK(near_eq(merged_bb.Max.y, row1_y1, 1.1f));
    // Regular cell background stays within its own column
    TASK_CHECK(near_eq(normal_bb.Min.x, col2_minx, 1.1f));
    TASK_CHECK(near_eq(normal_bb.Max.x, col2_maxx, 1.1f));
    return 0;
}

// With two merged cells in one row, only the boundaries interior to a merged cell lose their line.
int test_borders_two_spans_borders()
{
    TaskApp app;
    const ImU32 light_col = IM_COL32(90, 160, 250, 255);
    ImGuiTable* tbl = nullptr;
    float row0_y1 = 0.0f, row1_y1 = 0.0f, row2_y1 = 0.0f;
    float bound[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    app.frame([&] {
        ImGui::PushStyleColor(ImGuiCol_TableBorderLight, light_col);
        ImGui::BeginTable("two_spans_borders_t", 5, SPAN_FLAGS, ImVec2(560, 0));
        ImGui::TableSetupColumn("A", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        ImGui::TableSetupColumn("B", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        ImGui::TableSetupColumn("C", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        ImGui::TableSetupColumn("D", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        ImGui::TableSetupColumn("E", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        tbl = ImGui::GetCurrentTable();
        ImGui::TableNextRow(); // row 0: two merged cells
        row0_y1 = tbl->RowPosY1;
        ImGui::TableSetColumnSpan(0, 2); // A + B
        ImGui::Dummy(ImVec2(10, 20));
        ImGui::TableNextColumn();
        ImGui::TableSetColumnSpan(2, 2); // C + D
        ImGui::Dummy(ImVec2(10, 20));
        ImGui::TableNextColumn();
        ImGui::Dummy(ImVec2(10, 20));
        ImGui::TableNextRow(); // row 1: regular cells
        row1_y1 = tbl->RowPosY1;
        for (int c = 0; c < 5; c++)
        {
            ImGui::TableSetColumnIndex(c);
            ImGui::Dummy(ImVec2(10, 20));
        }
        ImGui::EndTable();
        ImGui::PopStyleColor();
        row2_y1 = tbl->RowPosY2;
        for (int c = 0; c < 4; c++)
            bound[c] = tbl->Columns[c].MaxX;
    });
    ImVector<ImVec2> light;
    collect_vertices(light_col, light);
    const float mid0 = (row0_y1 + row1_y1) * 0.5f;
    const float mid1 = (row1_y1 + row2_y1) * 0.5f;
    // Boundaries interior to a merged cell (A|B and C|D) lose their line only during row 0
    TASK_CHECK(!line_covers(light, true, bound[0], mid0));
    TASK_CHECK(!line_covers(light, true, bound[2], mid0));
    TASK_CHECK(line_covers(light, true, bound[0], mid1));
    TASK_CHECK(line_covers(light, true, bound[2], mid1));
    // Boundaries between separate cells (B|C and D|E) keep their line in every row
    TASK_CHECK(line_covers(light, true, bound[1], mid0));
    TASK_CHECK(line_covers(light, true, bound[3], mid0));
    TASK_CHECK(line_covers(light, true, bound[1], mid1));
    TASK_CHECK(line_covers(light, true, bound[3], mid1));
    return 0;
}

//-------------------------------------------------------------------------
// lifecycle
//-------------------------------------------------------------------------

// Ending a merged cell (TableNextColumn, TableSetColumnIndex, TableNextRow, EndTable) fully
// restores the regular per-column work area and clip rect; following rows traverse normally.
int test_lifecycle_span_end_transitions()
{
    TaskApp app;
    ImGuiTable* tbl = nullptr;
    ImGuiTable* after = nullptr;
    float r0_c_wmin = 0.0f, r0_c_wmax = 0.0f, r0_c_clip = 0.0f;
    float r1_a_wmax = 0.0f, r1_a_clip = 0.0f, r1_b_wmax = 0.0f;
    int r3_idx[3] = { -1, -1, -1 };
    float r3_wmax[3] = { 0.0f, 0.0f, 0.0f };
    float exp_c_wmin = 0.0f, exp_c_wmax = 0.0f, exp_c_clip = 0.0f;
    float exp_a_wmax = 0.0f, exp_a_clip = 0.0f, exp_b_wmax = 0.0f;
    float exp_wmax[3] = { 0.0f, 0.0f, 0.0f };
    float after_avail = 0.0f;
    int after_spans = -1;
    app.frame([&] {
        ImGui::BeginTable("life_t", 3, SPAN_FLAGS, ImVec2(340, 0));
        ImGui::TableSetupColumn("A", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        ImGui::TableSetupColumn("B", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        ImGui::TableSetupColumn("C", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        tbl = ImGui::GetCurrentTable();

        // Row 0: merged cell, then TableNextColumn() into a regular cell
        ImGui::TableNextRow();
        ImGui::TableSetColumnSpan(0, 2);
        ImGui::Dummy(ImVec2(10, 20));
        ImGui::TableNextColumn();
        r0_c_wmin = ImGui::GetCurrentWindow()->WorkRect.Min.x;
        r0_c_wmax = ImGui::GetCurrentWindow()->WorkRect.Max.x;
        r0_c_clip = ImGui::GetCurrentWindow()->ClipRect.Max.x;
        ImGui::Dummy(ImVec2(10, 20));

        // Row 1: merged cell, then TableSetColumnIndex() back to a regular cell of column 0
        ImGui::TableNextRow();
        ImGui::TableSetColumnSpan(0, 2);
        ImGui::Dummy(ImVec2(10, 20));
        ImGui::TableSetColumnIndex(0);
        r1_a_wmax = ImGui::GetCurrentWindow()->WorkRect.Max.x;
        r1_a_clip = ImGui::GetCurrentWindow()->ClipRect.Max.x;
        ImGui::Dummy(ImVec2(10, 20));
        ImGui::TableSetColumnIndex(1);
        r1_b_wmax = ImGui::GetCurrentWindow()->WorkRect.Max.x;
        ImGui::Dummy(ImVec2(10, 20));

        // Row 2: merged cell ended directly by TableNextRow()
        ImGui::TableNextRow();
        ImGui::TableSetColumnSpan(0, 2);
        ImGui::Dummy(ImVec2(10, 20));

        // Row 3: regular traversal with TableNextColumn()
        ImGui::TableNextRow();
        for (int c = 0; c < 3; c++)
        {
            ImGui::TableNextColumn();
            r3_idx[c] = ImGui::TableGetColumnIndex();
            r3_wmax[c] = ImGui::GetCurrentWindow()->WorkRect.Max.x;
            ImGui::Dummy(ImVec2(10, 20));
        }

        // Row 4: merged cell still open when EndTable() is called
        ImGui::TableNextRow();
        ImGui::TableSetColumnSpan(0, 2);
        ImGui::Dummy(ImVec2(10, 20));
        ImGui::EndTable();
        exp_c_wmin = tbl->Columns[2].WorkMinX;
        exp_c_wmax = tbl->Columns[2].WorkMaxX;
        exp_c_clip = tbl->Columns[2].ClipRect.Max.x;
        exp_a_wmax = tbl->Columns[0].WorkMaxX;
        exp_a_clip = tbl->Columns[0].ClipRect.Max.x;
        exp_b_wmax = tbl->Columns[1].WorkMaxX;
        for (int c = 0; c < 3; c++)
            exp_wmax[c] = tbl->Columns[c].WorkMaxX;

        // Another table right after: must start with clean state
        ImGui::BeginTable("after_t", 2, SPAN_FLAGS, ImVec2(240, 0));
        ImGui::TableSetupColumn("X", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        ImGui::TableSetupColumn("Y", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        after = ImGui::GetCurrentTable();
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        after_avail = ImGui::GetContentRegionAvail().x;
        after_spans = after->Spans.Size;
        ImGui::Dummy(ImVec2(10, 20));
        ImGui::EndTable();
    });
    // Cell after a merged cell gets its own work area and clip rect back
    TASK_CHECK(r0_c_wmin == exp_c_wmin);
    TASK_CHECK(r0_c_wmax == exp_c_wmax);
    TASK_CHECK(r0_c_clip == exp_c_clip);
    // TableSetColumnIndex() ends the merged cell completely
    TASK_CHECK(r1_a_wmax == exp_a_wmax);
    TASK_CHECK(r1_a_clip == exp_a_clip);
    TASK_CHECK(r1_b_wmax == exp_b_wmax);
    // Next row traverses columns normally
    TASK_CHECK(r3_idx[0] == 0 && r3_idx[1] == 1 && r3_idx[2] == 2);
    TASK_CHECK(r3_wmax[0] == exp_wmax[0]);
    TASK_CHECK(r3_wmax[1] == exp_wmax[1]);
    TASK_CHECK(r3_wmax[2] == exp_wmax[2]);
    // The following table is unaffected
    TASK_CHECK(near_eq(after_avail, 100.0f, 1.0f));
    TASK_CHECK(after_spans == 0);
    return 0;
}

// Invalid requests return false and leave the current cell untouched; a count of 1 behaves
// exactly like TableSetColumnIndex(); unsupported contexts (headers, scrolling) are rejected.
int test_lifecycle_failed_calls_keep_cell()
{
    TaskApp app;
    const ImGuiTableFlags flags = SPAN_FLAGS | ImGuiTableFlags_Hideable;
    ImGuiTable* tbl = nullptr;
    bool before_row = true, too_many = true, neg_col = true, zero_count = true, bad_col = true, hidden_start = true;
    bool in_header = true, in_scroll = true;
    bool count1_ret = false;
    int index_after_fails = -1, count1_index = -1, count1_spans = -1;
    float wmax_before = 0.0f, clip_before = 0.0f, wmax_after = 0.0f, clip_after = 0.0f, count1_wmax = 0.0f, exp_c_wmax = 0.0f;
    ImVec2 text_min(0, 0);
    float exp_a_wmax = 0.0f;
    // Run two frames: column hiding requested on the first frame is effective from the second one
    for (int f = 0; f < 2; f++)
    {
        app.frame([&] {
            ImGui::BeginTable("fail_t", 3, flags, ImVec2(340, 0));
            ImGui::TableSetupColumn("A", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            ImGui::TableSetupColumn("B", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            ImGui::TableSetupColumn("C", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            tbl = ImGui::GetCurrentTable();
            ImGui::TableSetColumnEnabled(1, false); // hide B
            before_row = ImGui::TableSetColumnSpan(0, 2); // not inside a row yet
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            wmax_before = ImGui::GetCurrentWindow()->WorkRect.Max.x;
            clip_before = ImGui::GetCurrentWindow()->ClipRect.Max.x;
            too_many = ImGui::TableSetColumnSpan(0, 99); // not enough enabled columns
            neg_col = ImGui::TableSetColumnSpan(-1, 2);
            zero_count = ImGui::TableSetColumnSpan(0, 0);
            bad_col = ImGui::TableSetColumnSpan(9, 1);
            hidden_start = ImGui::TableSetColumnSpan(1, 2); // B is hidden
            index_after_fails = ImGui::TableGetColumnIndex();
            wmax_after = ImGui::GetCurrentWindow()->WorkRect.Max.x;
            clip_after = ImGui::GetCurrentWindow()->ClipRect.Max.x;
            ImGui::TextUnformatted("ok");
            text_min = ImGui::GetItemRectMin();
            count1_ret = ImGui::TableSetColumnSpan(2, 1); // equivalent to TableSetColumnIndex(2)
            count1_index = ImGui::TableGetColumnIndex();
            count1_spans = tbl->Spans.Size;
            count1_wmax = ImGui::GetCurrentWindow()->WorkRect.Max.x;
            ImGui::Dummy(ImVec2(10, 20));
            // Header rows are not supported
            ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
            ImGui::TableSetColumnIndex(0);
            in_header = ImGui::TableSetColumnSpan(0, 2);
            ImGui::EndTable();
            exp_a_wmax = tbl->Columns[0].WorkMaxX;
            exp_c_wmax = tbl->Columns[2].WorkMaxX;

            // Scrolling tables are not supported
            ImGui::BeginTable("scroll_t", 3, flags | ImGuiTableFlags_ScrollX, ImVec2(340, 100));
            ImGui::TableSetupColumn("A", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            ImGui::TableSetupColumn("B", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            ImGui::TableSetupColumn("C", ImGuiTableColumnFlags_WidthFixed, 100.0f);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            in_scroll = ImGui::TableSetColumnSpan(0, 2);
            ImGui::Dummy(ImVec2(10, 20));
            ImGui::EndTable();
        });
    }
    TASK_CHECK(!before_row);
    TASK_CHECK(!too_many);
    TASK_CHECK(!neg_col);
    TASK_CHECK(!zero_count);
    TASK_CHECK(!bad_col);
    TASK_CHECK(!hidden_start);
    TASK_CHECK(index_after_fails == 0);        // still in the same cell
    TASK_CHECK(wmax_after == wmax_before);     // work area untouched
    TASK_CHECK(clip_after == clip_before);     // clip rect untouched
    TASK_CHECK(wmax_before == exp_a_wmax);
    TASK_CHECK(text_min.x < exp_a_wmax);       // submitted text lands in column 0
    TASK_CHECK(count1_ret);
    TASK_CHECK(count1_index == 2);             // count of 1 moves to the column like TableSetColumnIndex
    TASK_CHECK(count1_spans == 0);             // ...and records no merged cell
    TASK_CHECK(count1_wmax == exp_c_wmax);
    TASK_CHECK(!in_header);
    TASK_CHECK(!in_scroll);
    return 0;
}

// A table using merged cells and a plain 3-column control table side by side in the same frame:
// the control table keeps its regular traversal, geometry and full-height borders.
int test_lifecycle_two_tables_isolation()
{
    TaskApp app;
    const ImU32 light_col = IM_COL32(250, 120, 60, 255);
    ImGuiTable* span_tbl = nullptr;
    ImGuiTable* plain = nullptr;
    bool span_ret = false;
    float span_wmax = 0.0f, exp_span_wmax = 0.0f;
    int plain_idx[3] = { -1, -1, -1 };
    float plain_avail0 = 0.0f, plain_wmax1 = 0.0f, exp_plain_wmax1 = 0.0f;
    float plain_row_y1 = 0.0f, plain_row_y2 = 0.0f;
    float plain_bound0 = 0.0f, plain_bound1 = 0.0f;
    int plain_spans = -1;
    app.frame([&] {
        ImGui::BeginTable("spans", 3, SPAN_FLAGS, ImVec2(340, 0));
        ImGui::TableSetupColumn("A", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        ImGui::TableSetupColumn("B", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        ImGui::TableSetupColumn("C", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        span_tbl = ImGui::GetCurrentTable();
        ImGui::TableNextRow();
        span_ret = ImGui::TableSetColumnSpan(0, 2);
        span_wmax = ImGui::GetCurrentWindow()->WorkRect.Max.x;
        ImGui::Dummy(ImVec2(10, 20));
        ImGui::TableNextColumn();
        ImGui::Dummy(ImVec2(10, 20));
        ImGui::EndTable();
        exp_span_wmax = span_tbl->Columns[1].WorkMaxX;

        ImGui::PushStyleColor(ImGuiCol_TableBorderLight, light_col);
        ImGui::BeginTable("plain", 3, SPAN_FLAGS, ImVec2(340, 0));
        ImGui::TableSetupColumn("A", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        ImGui::TableSetupColumn("B", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        ImGui::TableSetupColumn("C", ImGuiTableColumnFlags_WidthFixed, 100.0f);
        plain = ImGui::GetCurrentTable();
        ImGui::TableNextRow();
        plain_row_y1 = plain->RowPosY1;
        for (int c = 0; c < 3; c++)
        {
            ImGui::TableNextColumn();
            plain_idx[c] = ImGui::TableGetColumnIndex();
            if (c == 0)
                plain_avail0 = ImGui::GetContentRegionAvail().x;
            if (c == 1)
                plain_wmax1 = ImGui::GetCurrentWindow()->WorkRect.Max.x;
            ImGui::Dummy(ImVec2(10, 20));
        }
        ImGui::EndTable();
        ImGui::PopStyleColor();
        plain_row_y2 = plain->RowPosY2;
        exp_plain_wmax1 = plain->Columns[1].WorkMaxX;
        plain_bound0 = plain->Columns[0].MaxX;
        plain_bound1 = plain->Columns[1].MaxX;
        plain_spans = plain->Spans.Size;
    });
    TASK_CHECK(span_ret);
    TASK_CHECK(span_wmax == exp_span_wmax); // merged cell works in the first table
    // Control table: regular traversal and geometry
    TASK_CHECK(plain_idx[0] == 0 && plain_idx[1] == 1 && plain_idx[2] == 2);
    TASK_CHECK(near_eq(plain_avail0, 100.0f, 1.0f));
    TASK_CHECK(plain_wmax1 == exp_plain_wmax1);
    TASK_CHECK(plain_spans == 0); // no merged cell state leaked into the control table
    // Control table: inner vertical borders run full height
    ImVector<ImVec2> light;
    collect_vertices(light_col, light);
    const float mid = (plain_row_y1 + plain_row_y2) * 0.5f;
    TASK_CHECK(line_covers(light, true, plain_bound0, mid));
    TASK_CHECK(line_covers(light, true, plain_bound1, mid));
    return 0;
}

} // namespace

const struct task_case task_cases[] = {
    { "geometry", "merged_cell_metrics", test_geometry_merged_cell_metrics },
    { "geometry", "reorder_and_hidden_columns", test_geometry_reorder_and_hidden_columns },
    { "geometry", "stretch_columns", test_geometry_stretch_columns },
    { "geometry", "two_spans_one_row", test_geometry_two_spans_one_row },
    { "interaction", "button_hover_click", test_interaction_button_hover_click },
    { "interaction", "input_text_edit", test_interaction_input_text_edit },
    { "borders", "inner_v_gap_and_row_borders", test_borders_inner_v_gap_and_row_borders },
    { "borders", "cell_bg_covers_span", test_borders_cell_bg_covers_span },
    { "borders", "two_spans_borders", test_borders_two_spans_borders },
    { "lifecycle", "span_end_transitions", test_lifecycle_span_end_transitions },
    { "lifecycle", "failed_calls_keep_cell", test_lifecycle_failed_calls_keep_cell },
    { "lifecycle", "two_tables_isolation", test_lifecycle_two_tables_isolation },
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
