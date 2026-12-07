#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <set>
#include <optional>
#include <algorithm>
#include <memory>
#include <iostream>
#include "ScintillaTypes.h"
#include "ILoader.h"
#include "ILexer.h"
#include "Debugging.h"
#include "CharacterCategoryMap.h"
#include "Position.h"
#include "SplitVector.h"
#include "Partitioning.h"
#include "RunStyles.h"
#include "CellBuffer.h"
#include "CharClassify.h"
#include "Decoration.h"
#include "CaseFolder.h"
#include "Document.h"
#include "catch.hpp"
using namespace Scintilla;
using namespace Scintilla::Internal;
namespace {
std::string contents(Document &d) {
    std::string text(d.Length(), '\0');
    d.GetCharRange(text.data(), 0, d.Length());
    return text;
}
struct Observer : DocWatcher {
    int modifications = 0;
    void NotifyModifyAttempt(Document *, void *) override {}
    void NotifySavePoint(Document *, void *, bool) override {}
    void NotifyModified(Document *, DocModification, void *) override { ++modifications; }
    void NotifyDeleted(Document *, void *) noexcept override {}
    void NotifyStyleNeeded(Document *, void *, Sci::Position) override {}
    void NotifyErrorOccurred(Document *, void *, Status) override {}
};
}
TEST_CASE("real document grouped edits and observers", "[author]") {
    Document d(DocumentOption::Default);
    d.InsertString(0, "abc\ndef", 7);
    d.DeleteUndoHistory();
    d.SetSavePoint();
    Observer a, b;
    REQUIRE(d.AddWatcher(&a, nullptr));
    REQUIRE(d.AddWatcher(&b, nullptr));
    d.BeginUndoAction();
    d.DeleteChars(0, 1);
    d.InsertString(0, "XY", 2);
    d.EndUndoAction();
    REQUIRE(contents(d) == "XYbc\ndef");
    REQUIRE_FALSE(d.IsSavePoint());
    d.Undo();
    REQUIRE(contents(d) == "abc\ndef");
    REQUIRE(d.IsSavePoint());
    REQUIRE(d.CanRedo());
    d.Redo();
    REQUIRE(contents(d) == "XYbc\ndef");
    REQUIRE(a.modifications > 0);
    REQUIRE(a.modifications == b.modifications);
    d.RemoveWatcher(&a, nullptr);
    d.RemoveWatcher(&b, nullptr);
    std::cout << "GROUP_UNDO_REDO_OBSERVERS_OK\n";
}
TEST_CASE("real UTF16 conversion and decoration migration", "[author]") {
    Document d(DocumentOption::Default);
    d.SetDBCSCodePage(65001);
    const std::string text = "a\xf0\x9f\x98\x80" "b\r\nc";
    d.InsertString(0, text);
    REQUIRE(d.GetRelativePositionUTF16(0, 3) == 5);
    REQUIRE(d.LineFromPosition(8) == 1);
    d.DecorationSetCurrentIndicator(8);
    d.DecorationFillRange(5, 17, 1);
    REQUIRE(d.decorations->ValueAt(8, 5) == 17);
    d.InsertString(0, "Q", 1);
    REQUIRE(d.decorations->ValueAt(8, 6) == 17);
    REQUIRE(contents(d) == "Q" + text);
    std::cout << "UTF16_CRLF_INDICATOR_OK\n";
}
