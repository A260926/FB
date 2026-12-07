/** @file testDiagnosticTracker.cxx
 ** Unit tests for DiagnosticTracker: late diagnostics mapped through text history.
 **/

#include <cstddef>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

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
#include "DiagnosticTracker.h"

#include "catch.hpp"

using namespace Scintilla;
using namespace Scintilla::Internal;

namespace {

std::string Contents(const Document &d) {
	std::string text(static_cast<size_t>(d.LengthNoExcept()), '\0');
	if (d.LengthNoExcept() > 0) {
		d.GetCharRange(text.data(), 0, d.LengthNoExcept());
	}
	return text;
}

int IndicatorValueAt(const Document &d, int indicator, Sci::Position position) {
	return d.decorations->ValueAt(indicator, position);
}

// True if any byte in [start, end) has a non-zero value for the indicator.
bool IndicatorCovers(const Document &d, int indicator, Sci::Position start, Sci::Position end) {
	for (Sci::Position p = start; p < end; p++) {
		if (IndicatorValueAt(d, indicator, p) != 0) {
			return true;
		}
	}
	return false;
}

// Byte offset of a line/UTF-16 column in the current document.
Sci::Position PositionOf(const Document &d, Sci::Line line, Sci::Position column) {
	const Sci::Position lineStart = d.LineStart(line);
	Sci::Position p = lineStart;
	Sci::Position utf16 = 0;
	while (utf16 < column && p < d.LineEnd(line)) {
		const Sci::Position next = d.NextPosition(p, 1);
		utf16 += (next - p > 3) ? 2 : 1;
		p = next;
	}
	return p;
}

Diagnostic MakeDiagnostic(int id, Sci::Line line, Sci::Position column,
	Sci::Line endLine, Sci::Position endColumn) {
	return Diagnostic(id, line, column, endLine, endColumn);
}

} // namespace

TEST_CASE("DiagnosticTracker enable revision and provider registration", "[diagnostics]") {
	Document doc(DocumentOption::Default);
	REQUIRE(doc.CodePage() == CpUtf8);
	doc.InsertString(0, "a\xf0\x9f\x98\x80" "b\r\nc", 9);
	DiagnosticTracker *tracker = doc.GetDiagnosticTracker();
	REQUIRE_FALSE(tracker->Enabled());
	REQUIRE(tracker->CurrentRevision() == 0);

	REQUIRE(tracker->Enable().Ok());
	REQUIRE(tracker->Enabled());
	REQUIRE(tracker->CurrentRevision() == 0);

	REQUIRE(tracker->RegisterProvider("one", 6).Ok());
	REQUIRE(tracker->HasProvider("one"));
	REQUIRE(tracker->IndicatorForProvider("one") == 6);

	// Duplicate indicator and duplicate name are rejected.
	REQUIRE(tracker->RegisterProvider("two", 6).status == DiagnosticStatus::IndicatorAlreadyUsed);
	REQUIRE(tracker->RegisterProvider("one", 7).status == DiagnosticStatus::ProviderAlreadyRegistered);
	REQUIRE(tracker->RegisterProvider("two", -1).status == DiagnosticStatus::InvalidIndicator);
	REQUIRE(tracker->RegisterProvider("two", IndicatorMax + 1).status == DiagnosticStatus::InvalidIndicator);

	// Style changes do not advance the revision.
	doc.StartStyling(0);
	doc.SetStyleFor(8, 1);
	REQUIRE(tracker->CurrentRevision() == 0);

	// A real insertion advances the revision.
	doc.InsertString(4, "!", 1);
	REQUIRE(tracker->CurrentRevision() == 1);
}

TEST_CASE("DiagnosticTracker late batch maps across lines and emoji", "[diagnostics]") {
	Document doc(DocumentOption::Default);
	// "a😀b\r\nc": line 0 is a,emoji,b; line 1 is c.
	doc.InsertString(0, "a\xf0\x9f\x98\x80" "b\r\nc", 9);
	DiagnosticTracker *tracker = doc.GetDiagnosticTracker();
	REQUIRE(tracker->Enable().Ok());
	REQUIRE(tracker->RegisterProvider("check", 7).Ok());

	// Range (0,3)..(0,4) selects b. The emoji is two UTF-16 columns, so b
	// starts at column 3.
	const std::vector<Diagnostic> batch{ MakeDiagnostic(101, 0, 3, 0, 4) };
	REQUIRE(tracker->Publish("check", 1, tracker->CurrentRevision(), batch).Ok());
	REQUIRE(tracker->CurrentRevision() == 0);

	// The live set still describes the same b.
	const std::vector<Diagnostic> live = tracker->LiveDiagnostics("check");
	REQUIRE(live.size() == 1);
	REQUIRE(live[0].id == 101);
	REQUIRE(live[0].line == 0);
	REQUIRE(live[0].column == 3);
	REQUIRE(live[0].endColumn == 4);

	// The real indicator covers b's single UTF-8 byte, not the emoji bytes.
	const Sci::Position bByte = 5;	// a=0, emoji=1..4, b=5
	REQUIRE(doc.decorations->ValueAt(7, bByte) == 101);
	REQUIRE(doc.decorations->ValueAt(7, 1) == 0);
	REQUIRE(doc.decorations->ValueAt(7, 2) == 0);
	REQUIRE(doc.decorations->ValueAt(7, 4) == 0);
	REQUIRE(doc.decorations->ValueAt(7, 6) == 0);

	// Insert "Q\n" at the start. The b result shifts to line 1, columns 3..4.
	doc.InsertString(0, "Q\n", 2);
	REQUIRE(tracker->CurrentRevision() == 1);
	REQUIRE(Contents(doc) == std::string("Q\n") + "a\xf0\x9f\x98\x80" "b\r\nc");
	const std::vector<Diagnostic> moved = tracker->LiveDiagnostics("check");
	REQUIRE(moved.size() == 1);
	REQUIRE(moved[0].id == 101);
	REQUIRE(moved[0].line == 1);
	REQUIRE(moved[0].column == 3);
	REQUIRE(moved[0].endColumn == 4);
	const Sci::Position movedB = PositionOf(doc, 1, 3);
	REQUIRE(IndicatorValueAt(doc, 7, movedB) == 101);
	REQUIRE(IndicatorValueAt(doc, 7, movedB - 1) == 0);	// emoji trail byte
	REQUIRE(IndicatorValueAt(doc, 7, movedB + 1) == 0);	// end of b

	// Now delete the character inside b. The result is invalidated and the
	// decoration disappears; undo does not resurrect it.
	doc.DeleteChars(movedB, 1);
	REQUIRE(tracker->CurrentRevision() == 2);
	REQUIRE(tracker->LiveDiagnostics("check").empty());
	REQUIRE(IndicatorCovers(doc, 7, 0, doc.LengthNoExcept()) == false);
	doc.Undo();
	REQUIRE(Contents(doc) == std::string("Q\n") + "a\xf0\x9f\x98\x80" "b\r\nc");
	REQUIRE(tracker->LiveDiagnostics("check").empty());
	REQUIRE(IndicatorCovers(doc, 7, 0, doc.LengthNoExcept()) == false);
}

TEST_CASE("DiagnosticTracker insertion boundaries deletion adjacency and undo redo", "[diagnostics]") {
	Document doc(DocumentOption::Default);
	doc.InsertString(0, "abcdef", 6);
	DiagnosticTracker *tracker = doc.GetDiagnosticTracker();
	REQUIRE(tracker->Enable().Ok());
	REQUIRE(tracker->RegisterProvider("p", 5).Ok());
	// Range covers "bcd": columns 1..4 of line 0.
	REQUIRE(tracker->Publish("p", 1, 0, { MakeDiagnostic(11, 0, 1, 0, 4) }).Ok());
	REQUIRE(IndicatorValueAt(doc, 5, 2) == 11);

	// Insertion exactly at the start shifts the range right.
	doc.InsertString(1, "X", 1);	// "aXbcdef"
	REQUIRE(tracker->CurrentRevision() == 1);
	{
		const std::vector<Diagnostic> live = tracker->LiveDiagnostics("p");
		REQUIRE(live.size() == 1);
		REQUIRE(live[0].column == 2);
		REQUIRE(live[0].endColumn == 5);
	}
	// The originally covered bytes moved by one: X is not decorated.
	REQUIRE(IndicatorValueAt(doc, 5, 1) == 0);
	REQUIRE(IndicatorValueAt(doc, 5, 2) == 11);
	REQUIRE(IndicatorValueAt(doc, 5, 4) == 11);
	REQUIRE(IndicatorValueAt(doc, 5, 5) == 0);

	// Insertion exactly at the end does not extend the range.
	doc.InsertString(5, "Y", 1);	// "aXbcdYef"
	{
		const std::vector<Diagnostic> live = tracker->LiveDiagnostics("p");
		REQUIRE(live.size() == 1);
		REQUIRE(live[0].column == 2);
		REQUIRE(live[0].endColumn == 5);
	}
	REQUIRE(IndicatorValueAt(doc, 5, 5) == 0);	// Y

	// Deletion adjacent before the start does not invalidate and shifts left.
	doc.DeleteChars(1, 1);	// remove X: "abcdYef"
	{
		const std::vector<Diagnostic> live = tracker->LiveDiagnostics("p");
		REQUIRE(live.size() == 1);
		REQUIRE(live[0].column == 1);
		REQUIRE(live[0].endColumn == 4);
	}
	REQUIRE(IndicatorValueAt(doc, 5, 1) == 11);
	REQUIRE(IndicatorValueAt(doc, 5, 3) == 11);

	// Deletion adjacent after the end does not invalidate either.
	doc.DeleteChars(4, 1);	// remove Y: "abcdef"
	{
		const std::vector<Diagnostic> live = tracker->LiveDiagnostics("p");
		REQUIRE(live.size() == 1);
		REQUIRE(live[0].column == 1);
		REQUIRE(live[0].endColumn == 4);
	}

	// An interior insertion invalidates, undo must not bring it back.
	doc.InsertString(2, "Z", 1);	// "abZcdef"
	REQUIRE(tracker->LiveDiagnostics("p").empty());
	REQUIRE(IndicatorCovers(doc, 5, 0, doc.LengthNoExcept()) == false);
	doc.Undo();
	REQUIRE(Contents(doc) == "abcdef");
	REQUIRE(tracker->LiveDiagnostics("p").empty());

	// Redo keeps it invalidated and moves nothing back.
	doc.Redo();
	REQUIRE(Contents(doc) == "abZcdef");
	REQUIRE(tracker->LiveDiagnostics("p").empty());

	// A fresh publish against the current revision brings the decoration back.
	REQUIRE(tracker->Publish("p", 2, tracker->CurrentRevision(),
		{ MakeDiagnostic(12, 0, 1, 0, 4) }).Ok());
	REQUIRE(IndicatorValueAt(doc, 5, 1) == 12);
}

TEST_CASE("DiagnosticTracker undo and redo advance revision for every delta", "[diagnostics]") {
	Document doc(DocumentOption::Default);
	doc.InsertString(0, "abc", 3);
	DiagnosticTracker *tracker = doc.GetDiagnosticTracker();
	REQUIRE(tracker->Enable().Ok());
	REQUIRE(tracker->RegisterProvider("u", 9).Ok());
	REQUIRE(tracker->Publish("u", 1, 0, { MakeDiagnostic(21, 0, 0, 0, 3) }).Ok());

	doc.BeginUndoAction();
	doc.InsertString(0, "X", 1);
	doc.InsertString(0, "Y", 1);
	doc.EndUndoAction();
	REQUIRE(tracker->CurrentRevision() == 2);

	const DiagnosticRevision beforeUndo = tracker->CurrentRevision();
	doc.Undo();	// two deltas
	REQUIRE(tracker->CurrentRevision() == beforeUndo + 2);
	const DiagnosticRevision afterUndo = tracker->CurrentRevision();
	doc.Redo();	// two deltas
	REQUIRE(tracker->CurrentRevision() == afterUndo + 2);

	// Source revision at the time of redo's completion reconstructs correctly.
	REQUIRE(tracker->EarliestAvailableRevision() == 0);
}

TEST_CASE("DiagnosticTracker rejects out of order, window, and invalid batches", "[diagnostics]") {
	Document doc(DocumentOption::Default);
	doc.InsertString(0, "line1\nline2\nline3", 17);
	DiagnosticTracker *tracker = doc.GetDiagnosticTracker();
	REQUIRE(tracker->Enable().Ok());
	REQUIRE(tracker->RegisterProvider("r", 8).Ok());

	// Sequence must increase for a provider.
	REQUIRE(tracker->Publish("r", 5, 0, { MakeDiagnostic(31, 0, 0, 0, 5) }).Ok());
	REQUIRE(tracker->Publish("r", 5, 0, {}).status == DiagnosticStatus::SequenceNotIncreasing);
	REQUIRE(tracker->Publish("r", 4, 0, {}).status == DiagnosticStatus::SequenceNotIncreasing);

	// A successful empty batch is a clear.
	REQUIRE(tracker->Publish("r", 6, 0, {}).Ok());
	REQUIRE(tracker->LiveDiagnostics("r").empty());

	// Future revision is rejected.
	doc.InsertString(doc.LengthNoExcept(), "!", 1);
	REQUIRE(tracker->CurrentRevision() == 1);
	REQUIRE(tracker->Publish("r", 7, tracker->CurrentRevision() + 1,
		{ MakeDiagnostic(32, 0, 0, 0, 5) }).status == DiagnosticStatus::RevisionInFuture);

	// Invalid line and column are rejected.
	REQUIRE(tracker->Publish("r", 7, 1,
		{ MakeDiagnostic(32, 5, 0, 5, 2) }).status == DiagnosticStatus::InvalidLine);
	REQUIRE(tracker->Publish("r", 7, 1,
		{ MakeDiagnostic(32, 0, 100, 0, 101) }).status == DiagnosticStatus::InvalidColumn);

	// Reversed / empty range.
	REQUIRE(tracker->Publish("r", 7, 1,
		{ MakeDiagnostic(32, 0, 3, 0, 3) }).status == DiagnosticStatus::EmptyRange);
	REQUIRE(tracker->Publish("r", 7, 1,
		{ MakeDiagnostic(32, 1, 0, 0, 0) }).status == DiagnosticStatus::EmptyRange);

	// Non-positive id.
	REQUIRE(tracker->Publish("r", 7, 1,
		{ MakeDiagnostic(0, 0, 0, 0, 1) }).status == DiagnosticStatus::InvalidIdentifier);

	// Duplicate id in batch.
	REQUIRE(tracker->Publish("r", 7, 1,
		{ MakeDiagnostic(33, 0, 0, 0, 1), MakeDiagnostic(33, 0, 1, 0, 2) })
		.status == DiagnosticStatus::DuplicateIdentifier);

	// Overlapping ranges.
	REQUIRE(tracker->Publish("r", 7, 1,
		{ MakeDiagnostic(34, 0, 0, 0, 2), MakeDiagnostic(35, 0, 1, 0, 3) })
		.status == DiagnosticStatus::OverlappingRanges);

	// Adjacent half-open ranges are allowed.
	REQUIRE(tracker->Publish("r", 7, 1,
		{ MakeDiagnostic(34, 0, 0, 0, 1), MakeDiagnostic(35, 0, 1, 0, 2) }).Ok());

	// Provider not found.
	REQUIRE(tracker->Publish("nope", 7, 1, {}).status == DiagnosticStatus::ProviderNotFound);

	// A rejected publish changed neither sequence nor the published set.
	REQUIRE(tracker->LiveDiagnostics("r").size() == 2);
}

TEST_CASE("DiagnosticTracker replay window limit rejects old and future sources", "[diagnostics]") {
	Document doc(DocumentOption::Default);
	doc.InsertString(0, "x", 1);
	DiagnosticTracker *tracker = doc.GetDiagnosticTracker();
	REQUIRE(tracker->Enable().Ok());
	REQUIRE(tracker->RegisterProvider("w", 4).Ok());

	// Do 64 edits; history keeps exactly 64 deltas.
	for (int i = 0; i < 65; i++) {
		doc.InsertString(doc.LengthNoExcept(), "x", 1);
	}
	REQUIRE(tracker->CurrentRevision() == 65);
	REQUIRE(tracker->EarliestAvailableRevision() == 1);

	// Revision 0 is now outside the window.
	REQUIRE(tracker->Publish("w", 1, 0, { MakeDiagnostic(41, 0, 0, 0, 1) })
		.status == DiagnosticStatus::RevisionBeforeWindow);
	// Revision 1 is the oldest available source.
	REQUIRE(tracker->Publish("w", 1, 1, { MakeDiagnostic(41, 0, 0, 0, 1) }).Ok());
	// Revision 66 is still in the future.
	REQUIRE(tracker->Publish("w", 2, 66, { MakeDiagnostic(42, 0, 0, 0, 1) })
		.status == DiagnosticStatus::RevisionInFuture);
}

TEST_CASE("DiagnosticTracker providers are isolated and indicators coexist", "[diagnostics]") {
	Document doc(DocumentOption::Default);
	doc.InsertString(0, "hello world", 11);
	DiagnosticTracker *tracker = doc.GetDiagnosticTracker();
	REQUIRE(tracker->Enable().Ok());
	REQUIRE(tracker->RegisterProvider("a", 3).Ok());
	REQUIRE(tracker->RegisterProvider("b", 4).Ok());

	REQUIRE(tracker->Publish("a", 1, 0, { MakeDiagnostic(51, 0, 0, 0, 5) }).Ok());
	REQUIRE(tracker->Publish("b", 1, 0, { MakeDiagnostic(52, 0, 6, 0, 11) }).Ok());

	// Both indicators are present at their own ranges and not elsewhere.
	REQUIRE(doc.decorations->ValueAt(3, 0) == 51);
	REQUIRE(doc.decorations->ValueAt(3, 6) == 0);
	REQUIRE(doc.decorations->ValueAt(4, 6) == 52);
	REQUIRE(doc.decorations->ValueAt(4, 0) == 0);

	// Publishing for a replaces only a's set.
	REQUIRE(tracker->Publish("a", 2, tracker->CurrentRevision(),
		{ MakeDiagnostic(53, 0, 0, 0, 2) }).Ok());
	REQUIRE(tracker->LiveDiagnostics("a").size() == 1);
	REQUIRE(tracker->LiveDiagnostics("b").size() == 1);
	REQUIRE(doc.decorations->ValueAt(4, 6) == 52);

	// Unregistering a releases indicator 3 but leaves b's indicator working.
	REQUIRE(tracker->UnregisterProvider("a"));
	REQUIRE(doc.decorations->ValueAt(3, 0) == 0);
	REQUIRE(doc.decorations->ValueAt(4, 6) == 52);
	REQUIRE_FALSE(tracker->HasProvider("a"));

	// Disabling clears b's indicator too and stops revisions.
	doc.InsertString(0, "Z", 1);
	REQUIRE(tracker->CurrentRevision() == 1);
	tracker->Disable();
	REQUIRE_FALSE(tracker->Enabled());
	REQUIRE(tracker->CurrentRevision() == 0);
	REQUIRE(IndicatorCovers(doc, 4, 0, doc.LengthNoExcept()) == false);
}

TEST_CASE("DiagnosticTracker watcher sees post delta state before notification order", "[diagnostics]") {
	Document doc(DocumentOption::Default);
	doc.InsertString(0, "abc", 3);
	DiagnosticTracker *tracker = doc.GetDiagnosticTracker();
	REQUIRE(tracker->Enable().Ok());
	REQUIRE(tracker->RegisterProvider("o", 2).Ok());
	REQUIRE(tracker->Publish("o", 1, 0, { MakeDiagnostic(61, 0, 0, 0, 3) }).Ok());

	struct Obs : DocWatcher {
		Document *doc = nullptr;
		DiagnosticTracker *tracker = nullptr;
		int indicator = 0;
		DiagnosticRevision seenRevision = -1;
		std::vector<Diagnostic> seenLive;
		bool seenIndicator = false;
		DiagnosticRevision beforeRevision = -1;

		void NotifyModifyAttempt(Document *, void *) override {}
		void NotifySavePoint(Document *, void *, bool) override {}
		void NotifyModified(Document *d, DocModification mh, void *) override {
			if (FlagSet(mh.modificationType, ModificationFlags::BeforeInsert) ||
				FlagSet(mh.modificationType, ModificationFlags::BeforeDelete)) {
				beforeRevision = tracker->CurrentRevision();
				return;
			}
			if (FlagSet(mh.modificationType, ModificationFlags::InsertText) ||
				FlagSet(mh.modificationType, ModificationFlags::DeleteText)) {
				seenRevision = tracker->CurrentRevision();
				seenLive = tracker->LiveDiagnostics("o");
				for (const Diagnostic &live : seenLive) {
					const Sci::Position p = PositionOf(*d, live.line, live.column);
					if (d->decorations->ValueAt(indicator, p) == live.id) {
						seenIndicator = true;
					}
				}
			}
		}
		void NotifyDeleted(Document *, void *) noexcept override {}
		void NotifyStyleNeeded(Document *, void *, Sci::Position) override {}
		void NotifyErrorOccurred(Document *, void *, Status) override {}
	} obs;

	obs.doc = &doc;
	obs.tracker = tracker;
	obs.indicator = 2;
	// Registered first but must still observe post-delta state.
	REQUIRE(doc.AddWatcher(&obs, nullptr));
	doc.InsertString(0, "Q", 1);
	REQUIRE(obs.beforeRevision == 0);
	REQUIRE(obs.seenRevision == 1);
	REQUIRE(obs.seenIndicator);
	REQUIRE(obs.seenLive.size() == 1);
	REQUIRE(obs.seenLive[0].column == 1);
	doc.RemoveWatcher(&obs, nullptr);

	// The default indicator range migration is visible too.
	REQUIRE(doc.decorations->ValueAt(2, 1) == 61);
	REQUIRE(doc.decorations->ValueAt(2, 0) == 0);
}

TEST_CASE("DiagnosticTracker insertion at end does not stretch the indicator run", "[diagnostics]") {
	Document doc(DocumentOption::Default);
	doc.InsertString(0, "abcdef", 6);
	DiagnosticTracker *tracker = doc.GetDiagnosticTracker();
	REQUIRE(tracker->Enable().Ok());
	REQUIRE(tracker->RegisterProvider("e", 6).Ok());
	REQUIRE(tracker->Publish("e", 1, 0, { MakeDiagnostic(101, 0, 1, 0, 4) }).Ok());
	REQUIRE(IndicatorValueAt(doc, 6, 3) == 101);
	REQUIRE(IndicatorValueAt(doc, 6, 4) == 0);

	// Scintilla's own migration extends a run through an insertion exactly at
	// its end; the tracker must rewrite the indicator so it does not grow.
	doc.InsertString(4, "Z", 1);	// "abcdZef"
	REQUIRE(tracker->CurrentRevision() == 1);
	REQUIRE(IndicatorValueAt(doc, 6, 3) == 101);
	REQUIRE(IndicatorValueAt(doc, 6, 4) == 0);	// Z not covered
	REQUIRE(IndicatorValueAt(doc, 6, 5) == 0);
	const std::vector<Diagnostic> live = tracker->LiveDiagnostics("e");
	REQUIRE(live.size() == 1);
	REQUIRE(live[0].column == 1);
	REQUIRE(live[0].endColumn == 4);

	// Insertion at the start does move the whole run.
	doc.InsertString(1, "Y", 1);	// "aYbcdZef"
	REQUIRE(IndicatorValueAt(doc, 6, 1) == 0);
	REQUIRE(IndicatorValueAt(doc, 6, 2) == 101);
	REQUIRE(IndicatorValueAt(doc, 6, 4) == 101);
	REQUIRE(IndicatorValueAt(doc, 6, 5) == 0);
	REQUIRE(tracker->LiveDiagnostics("e")[0].column == 2);
	REQUIRE(tracker->LiveDiagnostics("e")[0].endColumn == 5);
}

TEST_CASE("DiagnosticTracker requires a UTF-8 document", "[diagnostics]") {
	Document doc(DocumentOption::Default);
	doc.SetDBCSCodePage(0);	// not UTF-8
	DiagnosticTracker *tracker = doc.GetDiagnosticTracker();
	REQUIRE(tracker->Enable().status == DiagnosticStatus::UnsupportedEncoding);
	REQUIRE_FALSE(tracker->Enabled());
	REQUIRE(tracker->CurrentRevision() == 0);
}

TEST_CASE("DiagnosticTracker live results migrate through undo and redo", "[diagnostics]") {
	Document doc(DocumentOption::Default);
	doc.InsertString(0, "abc", 3);
	DiagnosticTracker *tracker = doc.GetDiagnosticTracker();
	REQUIRE(tracker->Enable().Ok());
	REQUIRE(tracker->RegisterProvider("h", 11).Ok());
	REQUIRE(tracker->Publish("h", 1, 0, { MakeDiagnostic(91, 0, 1, 0, 2) }).Ok());

	// Insertion at the start, then undo it. The diagnostic should end up back
	// on its original b, and its decoration with it.
	doc.InsertString(0, "Q\n", 2);
	REQUIRE(tracker->CurrentRevision() == 1);
	REQUIRE(tracker->LiveDiagnostics("h")[0].line == 1);
	REQUIRE(IndicatorValueAt(doc, 11, PositionOf(doc, 1, 1)) == 91);

	doc.Undo();
	REQUIRE(tracker->CurrentRevision() == 2);
	REQUIRE(tracker->LiveDiagnostics("h")[0].line == 0);
	REQUIRE(tracker->LiveDiagnostics("h")[0].column == 1);
	REQUIRE(IndicatorValueAt(doc, 11, 1) == 91);
	REQUIRE(IndicatorValueAt(doc, 11, 0) == 0);
	REQUIRE(IndicatorValueAt(doc, 11, 2) == 0);

	// Redo re-applies the insertion; the diagnostic follows again.
	doc.Redo();
	REQUIRE(tracker->CurrentRevision() == 3);
	REQUIRE(tracker->LiveDiagnostics("h")[0].line == 1);
	REQUIRE(IndicatorValueAt(doc, 11, PositionOf(doc, 1, 1)) == 91);
}

TEST_CASE("DiagnosticTracker surrogate pair splitting is rejected", "[diagnostics]") {
	Document doc(DocumentOption::Default);
	doc.InsertString(0, "\xf0\x9f\x98\x80", 4);	// one emoji, two UTF-16 columns
	DiagnosticTracker *tracker = doc.GetDiagnosticTracker();
	REQUIRE(tracker->Enable().Ok());
	REQUIRE(tracker->RegisterProvider("s", 1).Ok());

	// Columns 0..2 is the whole emoji and is valid.
	REQUIRE(tracker->Publish("s", 1, 0, { MakeDiagnostic(71, 0, 0, 0, 2) }).Ok());
	// Column 1 falls between the surrogate halves.
	REQUIRE(tracker->Publish("s", 2, 0, { MakeDiagnostic(72, 0, 1, 0, 2) })
		.status == DiagnosticStatus::ColumnSplitsSurrogatePair);
	REQUIRE(tracker->Publish("s", 2, 0, { MakeDiagnostic(72, 0, 0, 0, 1) })
		.status == DiagnosticStatus::ColumnSplitsSurrogatePair);
}

TEST_CASE("DiagnosticTracker multi-line range and partial batch invalidation", "[diagnostics]") {
	Document doc(DocumentOption::Default);
	doc.InsertString(0, "alpha\nbeta\ngamma", 15);
	DiagnosticTracker *tracker = doc.GetDiagnosticTracker();
	REQUIRE(tracker->Enable().Ok());
	REQUIRE(tracker->RegisterProvider("m", 10).Ok());

	// One diagnostic spans from the middle of line 0 into line 1 (crossing the
	// line terminator). Another sits separately on line 2, so they do not
	// overlap.
	REQUIRE(tracker->Publish("m", 1, 0, {
		MakeDiagnostic(81, 0, 2, 1, 3),
		MakeDiagnostic(82, 2, 0, 2, 2),
	}).Ok());

	REQUIRE(tracker->LiveDiagnostics("m").size() == 2);
	// The multi-line indicator covers the line terminator it spans.
	const Sci::Position line0 = doc.LineStart(0);
	const Sci::Position line1 = doc.LineStart(1);
	const Sci::Position line2 = doc.LineStart(2);
	REQUIRE(IndicatorValueAt(doc, 10, line0 + 2) == 81);
	REQUIRE(IndicatorValueAt(doc, 10, line1 - 1) == 81);	// newline
	REQUIRE(IndicatorValueAt(doc, 10, line1) == 81);
	REQUIRE(IndicatorValueAt(doc, 10, line1 + 2) == 81);
	REQUIRE(IndicatorValueAt(doc, 10, line1 + 3) == 0);	// end of range
	REQUIRE(IndicatorValueAt(doc, 10, line2 + 0) == 82);
	REQUIRE(IndicatorValueAt(doc, 10, line2 + 2) == 0);

	// Inserting inside line 1's part of the multi-line diagnostic eliminates
	// only that entry; the line-2 entry survives.
	doc.InsertString(line1 + 1, "Z", 1);	// "bZeta"
	REQUIRE(tracker->CurrentRevision() == 1);
	const std::vector<Diagnostic> live = tracker->LiveDiagnostics("m");
	REQUIRE(live.size() == 1);
	REQUIRE(live[0].id == 82);
	REQUIRE(IndicatorValueAt(doc, 10, doc.LineStart(1) + 1) == 0);

	// Publishing a mixed batch against the pre-insert revision drops only the
	// touched entry; the untouched one survives in the same publish.
	REQUIRE(tracker->Publish("m", 2, 0, {
		MakeDiagnostic(83, 0, 2, 1, 3),	// spans the insertion; invalidated
		MakeDiagnostic(84, 0, 0, 0, 1),	// untouched; survives
	}).Ok());
	REQUIRE(tracker->LiveDiagnostics("m").size() == 1);
	REQUIRE(tracker->LiveDiagnostics("m")[0].id == 84);
}


