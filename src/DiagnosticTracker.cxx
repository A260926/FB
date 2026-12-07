// Scintilla source code edit control
/** @file DiagnosticTracker.cxx
 ** Implements DiagnosticTracker: late diagnostics mapped through text history.
 **/
// This file is part of the diagnostic tracker helper and does not depend on
// any network protocol. It uses only the Document and decoration APIs.

#include <cstddef>
#include <algorithm>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <forward_list>
#include <memory>
#include <stdexcept>

#include "ScintillaTypes.h"
#include "ILoader.h"
#include "ILexer.h"
#include "Debugging.h"

#include "DiagnosticTracker.h"
#include "CharacterCategoryMap.h"
#include "Position.h"
#include "SplitVector.h"
#include "Partitioning.h"
#include "RunStyles.h"
#include "CellBuffer.h"
#include "PerLine.h"
#include "CharClassify.h"
#include "UniConversion.h"
#include "Decoration.h"
#include "CaseFolder.h"
#include "Document.h"

using namespace Scintilla;
using namespace Scintilla::Internal;

namespace Scintilla::Internal {

const char *DiagnosticStatusText(DiagnosticStatus status) noexcept {
	switch (status) {
	case DiagnosticStatus::Ok:
		return "ok";
	case DiagnosticStatus::NotEnabled:
		return "tracker is not enabled";
	case DiagnosticStatus::UnsupportedEncoding:
		return "only UTF-8 documents are supported";
	case DiagnosticStatus::ProviderAlreadyRegistered:
		return "provider already registered";
	case DiagnosticStatus::ProviderNotFound:
		return "provider not registered";
	case DiagnosticStatus::InvalidIndicator:
		return "indicator number out of range";
	case DiagnosticStatus::IndicatorAlreadyUsed:
		return "indicator already owned by another provider";
	case DiagnosticStatus::SequenceNotIncreasing:
		return "sequence must be greater than the last published sequence";
	case DiagnosticStatus::RevisionBeforeWindow:
		return "source revision is before the replay window";
	case DiagnosticStatus::RevisionInFuture:
		return "source revision is newer than the document";
	case DiagnosticStatus::InvalidLine:
		return "line number is out of range";
	case DiagnosticStatus::InvalidColumn:
		return "column is out of range";
	case DiagnosticStatus::ColumnSplitsSurrogatePair:
		return "column splits a surrogate pair";
	case DiagnosticStatus::EmptyRange:
		return "diagnostic range is empty or reversed";
	case DiagnosticStatus::InvalidIdentifier:
		return "diagnostic id must be a positive integer";
	case DiagnosticStatus::DuplicateIdentifier:
		return "duplicate diagnostic id in batch";
	case DiagnosticStatus::OverlappingRanges:
		return "diagnostic ranges overlap in batch";
	}
	return "unknown diagnostic status";
}

namespace {

struct LineSpan {
	Sci::Position start = 0;
	Sci::Position end = 0;
};

// Split reconstructed source text into lines. A line's end excludes its line
// terminator. A final empty line is produced when the text ends with an
// terminator, matching Scintilla's line model.
std::vector<LineSpan> SplitLines(const std::string &text, bool unicodeLineEnds) {
	std::vector<LineSpan> lines;
	const size_t length = text.size();
	size_t start = 0;
	while (true) {
		size_t end = length;
		size_t eolLength = 0;
		for (size_t p = start; p < length; p++) {
			const unsigned char ch = static_cast<unsigned char>(text[p]);
			if (ch == '\r') {
				end = p;
				eolLength = (p + 1 < length && text[p + 1] == '\n') ? 2 : 1;
				break;
			} else if (ch == '\n') {
				end = p;
				eolLength = 1;
				break;
			} else if (unicodeLineEnds && ch == 0xc2 && p + 1 < length &&
				static_cast<unsigned char>(text[p + 1]) == 0x85) {
				end = p;
				eolLength = 2;
				break;
			} else if (unicodeLineEnds && ch == 0xe2 && p + 2 < length &&
				static_cast<unsigned char>(text[p + 1]) == 0x80) {
				const unsigned char third = static_cast<unsigned char>(text[p + 2]);
				if (third == 0xa8 || third == 0xa9) {
					end = p;
					eolLength = 3;
					break;
				}
			}
		}
		lines.push_back(LineSpan{static_cast<Sci::Position>(start), static_cast<Sci::Position>(end)});
		if (eolLength == 0) {
			break;
		}
		start = end + eolLength;
	}
	if (lines.empty()) {
		lines.push_back(LineSpan{0, 0});
	}
	return lines;
}

struct ColumnResult {
	DiagnosticStatus status = DiagnosticStatus::Ok;
	Sci::Position byteOffset = 0;

	bool Ok() const noexcept {
		return status == DiagnosticStatus::Ok;
	}
};

// Convert a zero-based UTF-16 column within a line to a byte offset.
// Columns that would fall inside a 4-byte UTF-8 character (that is, between
// the halves of a surrogate pair) are rejected.
ColumnResult ColumnToByte(const std::string &text, const LineSpan &line, Sci::Position column) {
	if (column < 0) {
		return {DiagnosticStatus::InvalidColumn, 0};
	}
	if (column == 0) {
		return {DiagnosticStatus::Ok, line.start};
	}
	Sci::Position utf16 = 0;
	Sci::Position p = line.start;
	while (p < line.end) {
		int width = 1;
		if (static_cast<unsigned char>(text[static_cast<size_t>(p)]) >= 0x80) {
			const int status = UTF8Classify(text.data() + p, static_cast<size_t>(line.end - p));
			if (status & UTF8MaskInvalid) {
				width = 1;
			} else {
				width = status & UTF8MaskWidth;
			}
		}
		const Sci::Position units = (width > 3) ? 2 : 1;
		if (utf16 < column && column < utf16 + units) {
			return {DiagnosticStatus::ColumnSplitsSurrogatePair, 0};
		}
		if (column == utf16 + units) {
			return {DiagnosticStatus::Ok, p + width};
		}
		utf16 += units;
		p += width;
	}
	if (column == utf16) {
		return {DiagnosticStatus::Ok, line.end};
	}
	return {DiagnosticStatus::InvalidColumn, 0};
}

}

DiagnosticTracker::DiagnosticTracker(Document &document_) noexcept : document(document_) {
}

DiagnosticTracker::~DiagnosticTracker() {
	// Release this tracker's indicators while the Document and its decoration
	// list are still alive. Other indicator decorations are left alone.
	Disable();
}

DiagnosticResult DiagnosticTracker::Enable() {
	if (enabled) {
		return {};
	}
	if (document.CodePage() != CpUtf8) {
		return {DiagnosticStatus::UnsupportedEncoding, -1};
	}
	enabled = true;
	revision = 0;
	deltas.clear();
	pendingDeleteText.clear();
	pendingDeleteValid = false;
	for (Provider &provider : providers) {
		provider.live.clear();
		provider.sequence = 0;
		provider.hasPublished = false;
		provider.publishedRevision = 0;
		provider.indicatorInUse = false;
	}
	return {};
}

void DiagnosticTracker::Disable() {
	if (!enabled) {
		return;
	}
	for (Provider &provider : providers) {
		ClearProviderIndicator(provider);
		provider.live.clear();
		provider.sequence = 0;
		provider.hasPublished = false;
		provider.publishedRevision = 0;
		provider.indicatorInUse = false;
	}
	enabled = false;
	revision = 0;
	deltas.clear();
	pendingDeleteText.clear();
	pendingDeleteValid = false;
}

bool DiagnosticTracker::Enabled() const noexcept {
	return enabled;
}

DiagnosticRevision DiagnosticTracker::CurrentRevision() const noexcept {
	return enabled ? revision : 0;
}

DiagnosticRevision DiagnosticTracker::EarliestAvailableRevision() const noexcept {
	if (!enabled) {
		return 0;
	}
	DiagnosticRevision earliest = revision;
	for (auto it = deltas.rbegin(); it != deltas.rend(); ++it) {
		if (!it->replayable) {
			// The state before this delta cannot be reconstructed, so nothing
			// older is available either.
			earliest = it->revision;
			break;
		}
		earliest = std::max<DiagnosticRevision>(0, it->revision - 1);
	}
	return earliest;
}

DiagnosticTracker::Provider *DiagnosticTracker::FindProvider(std::string_view providerName) noexcept {
	for (Provider &provider : providers) {
		if (provider.name == providerName) {
			return &provider;
		}
	}
	return nullptr;
}

const DiagnosticTracker::Provider *DiagnosticTracker::FindProvider(std::string_view providerName) const noexcept {
	for (const Provider &provider : providers) {
		if (provider.name == providerName) {
			return &provider;
		}
	}
	return nullptr;
}

DiagnosticResult DiagnosticTracker::RegisterProvider(std::string_view providerName, int indicator) {
	if (FindProvider(providerName)) {
		return {DiagnosticStatus::ProviderAlreadyRegistered, -1};
	}
	if (indicator < 0 || indicator > IndicatorMax) {
		return {DiagnosticStatus::InvalidIndicator, -1};
	}
	for (const Provider &provider : providers) {
		if (provider.indicator == indicator) {
			return {DiagnosticStatus::IndicatorAlreadyUsed, -1};
		}
	}
	Provider provider;
	provider.name = std::string(providerName);
	provider.indicator = indicator;
	providers.push_back(std::move(provider));
	return {};
}

bool DiagnosticTracker::UnregisterProvider(std::string_view providerName) {
	for (auto it = providers.begin(); it != providers.end(); ++it) {
		if (it->name == providerName) {
			if (enabled) {
				ClearProviderIndicator(*it);
			}
			providers.erase(it);
			return true;
		}
	}
	return false;
}

bool DiagnosticTracker::HasProvider(std::string_view providerName) const noexcept {
	return FindProvider(providerName) != nullptr;
}

std::optional<int> DiagnosticTracker::IndicatorForProvider(std::string_view providerName) const {
	const Provider *provider = FindProvider(providerName);
	if (!provider) {
		return std::nullopt;
	}
	return provider->indicator;
}

std::string DiagnosticTracker::CurrentText() const {
	const Sci::Position length = document.LengthNoExcept();
	std::string text(static_cast<size_t>(length), '\0');
	if (length > 0) {
		document.GetCharRange(text.data(), 0, length);
	}
	return text;
}

bool DiagnosticTracker::ReconstructText(DiagnosticRevision revision_, std::string &text) const {
	text = CurrentText();
	for (auto it = deltas.rbegin(); it != deltas.rend(); ++it) {
		const TextDelta &delta = *it;
		if (delta.revision <= revision_) {
			continue;
		}
		if (!delta.replayable) {
			return false;
		}
		const size_t position = static_cast<size_t>(delta.position);
		const size_t length = static_cast<size_t>(delta.length);
		if (delta.insertion) {
			if (position + length > text.size()) {
				return false;
			}
			text.erase(position, length);
		} else {
			if (position > text.size()) {
				return false;
			}
			text.insert(position, delta.text);
		}
	}
	return true;
}

void DiagnosticTracker::AppendDelta(bool insertion, Sci::Position position, Sci::Position length,
	std::string_view text, bool replayable) {
	TextDelta delta;
	delta.revision = revision;
	delta.insertion = insertion;
	delta.position = position;
	delta.length = length;
	delta.text.assign(text.data(), text.size());
	delta.replayable = replayable;
	deltas.push_back(std::move(delta));
	if (deltas.size() > DiagnosticHistoryLimit) {
		deltas.erase(deltas.begin());
	}
}

void DiagnosticTracker::FillIndicatorRange(int indicator, Sci::Position start, Sci::Position end, int value) {
	if (end <= start || value == 0) {
		return;
	}
	const Sci::Position documentLength = document.LengthNoExcept();
	if (start < 0 || end > documentLength) {
		return;
	}
	document.decorations->SetCurrentIndicator(indicator);
	document.decorations->FillRange(start, value, end - start);
}

void DiagnosticTracker::SyncProviderIndicator(const Provider &provider,
	const std::vector<LiveDiagnostic> &replacement) {
	// Remove the provider's whole decoration, then repaint exactly the new live
	// set. Only this provider's indicator is touched, so other decorations and
	// other providers are unaffected. Deleting and refilling keeps the real
	// decoration authoritative even where Scintilla's run migration (for
	// example through an interior insertion) differs from the invalidation
	// rules required here.
	if (!provider.indicatorInUse) {
		return;
	}
	// Preserve the client's current indicator selection and value; the tracker
	// only paints its own indicator.
	const int savedIndicator = document.decorations->GetCurrentIndicator();
	const int savedValue = document.decorations->GetCurrentValue();
	document.decorations->DeleteIndicator(provider.indicator);
	for (const LiveDiagnostic &diagnostic : replacement) {
		FillIndicatorRange(provider.indicator, diagnostic.start, diagnostic.end, diagnostic.id);
	}
	document.decorations->SetCurrentIndicator(savedIndicator);
	document.decorations->SetCurrentValue(savedValue);
}

void DiagnosticTracker::ClearProviderIndicator(const Provider &provider) {
	if (!provider.indicatorInUse) {
		return;
	}
	document.decorations->DeleteIndicator(provider.indicator);
}

void DiagnosticTracker::ReplaceProviderIndicator(Provider &provider,
	const std::vector<LiveDiagnostic> &replacement) {
	// A successful publish makes this provider the owner of the indicator, so
	// paint it even when the replacement is empty (an empty set is a clear).
	provider.indicatorInUse = true;
	SyncProviderIndicator(provider, replacement);
}

void DiagnosticTracker::ApplyDeltaToLive(const TextDelta &delta) {
	for (Provider &provider : providers) {
		std::vector<LiveDiagnostic> surviving;
		surviving.reserve(provider.live.size());
		for (const LiveDiagnostic &diagnostic : provider.live) {
			Sci::Position start = diagnostic.start;
			Sci::Position end = diagnostic.end;
			bool alive = true;
			if (delta.insertion) {
				// An insertion strictly inside the range invalidates it.
				if (start < delta.position && delta.position < end) {
					alive = false;
				} else {
					// Insertion at the start shifts the whole range; insertion at
					// the end does not extend it.
					if (start >= delta.position) {
						start += delta.length;
					}
					if (end > delta.position) {
						end += delta.length;
					}
				}
			} else {
				// A deletion intersecting the range content invalidates it.
				// Adjacent deletions (ending at the start or starting at the end)
				// do not invalidate.
				if (delta.position < end && delta.position + delta.length > start) {
					alive = false;
				} else {
					if (start >= delta.position + delta.length) {
						start -= delta.length;
					}
					if (end >= delta.position + delta.length) {
						end -= delta.length;
					}
				}
			}
			if (alive) {
				LiveDiagnostic updated;
				updated.id = diagnostic.id;
				updated.start = start;
				updated.end = end;
				surviving.push_back(updated);
			}
		}
		const bool liveChanged = provider.live != surviving;
		provider.live = std::move(surviving);
		if (liveChanged || provider.indicatorInUse) {
			// Repaint even when the live set is unchanged: Scintilla's own run
			// migration extends a run through an insertion exactly at its end,
			// which differs from the required rule (insertion at the end must
			// not expand the range). Deleting and refilling from the live set
			// keeps the decoration authoritative.
			SyncProviderIndicator(provider, provider.live);
		}
	}
}

void DiagnosticTracker::ObserveModification(const DocModification &modification) {
	if (!enabled) {
		return;
	}

	if (FlagSet(modification.modificationType, ModificationFlags::BeforeDelete)) {
		if (modification.length > 0) {
			const Sci::Position position = modification.position;
			const Sci::Position length = modification.length;
			if (position >= 0 && position + length <= document.LengthNoExcept()) {
				pendingDeleteText.resize(static_cast<size_t>(length));
				document.GetCharRange(pendingDeleteText.data(), position, length);
				pendingDeletePosition = position;
				pendingDeleteLength = length;
				pendingDeleteValid = true;
			} else {
				pendingDeleteValid = false;
			}
		}
		return;
	}

	const bool insertion = FlagSet(modification.modificationType, ModificationFlags::InsertText);
	const bool deletion = FlagSet(modification.modificationType, ModificationFlags::DeleteText);
	if (!insertion && !deletion) {
		return;
	}

	std::string text;
	bool replayable = true;
	if (insertion) {
		// A stale BeforeDelete capture must not be reused for a later deletion.
		pendingDeleteValid = false;
		const Sci::Position position = modification.position;
		const Sci::Position length = modification.length;
		if (position >= 0 && length > 0 && position + length <= document.LengthNoExcept()) {
			// The text has landed, so read it back rather than trusting a
			// notification text pointer that may be transient.
			text.resize(static_cast<size_t>(length));
			document.GetCharRange(text.data(), position, length);
		} else {
			replayable = false;
		}
	} else {
		if (modification.text && modification.length > 0) {
			text.assign(modification.text, static_cast<size_t>(modification.length));
		} else if (pendingDeleteValid &&
			pendingDeletePosition == modification.position &&
			pendingDeleteLength == modification.length) {
			text = pendingDeleteText;
		} else {
			replayable = false;
		}
		pendingDeleteValid = false;
	}

	revision++;
	AppendDelta(insertion, modification.position, modification.length, text, replayable);
	ApplyDeltaToLive(deltas.back());
}

DiagnosticResult DiagnosticTracker::Publish(std::string_view providerName,
	DiagnosticSequence sequence,
	DiagnosticRevision sourceRevision,
	const std::vector<Diagnostic> &diagnostics) {
	if (!enabled) {
		return {DiagnosticStatus::NotEnabled, -1};
	}
	Provider *provider = FindProvider(providerName);
	if (!provider) {
		return {DiagnosticStatus::ProviderNotFound, -1};
	}
	if (provider->hasPublished && sequence <= provider->sequence) {
		return {DiagnosticStatus::SequenceNotIncreasing, -1};
	}
	if (sourceRevision > revision) {
		return {DiagnosticStatus::RevisionInFuture, -1};
	}
	if (sourceRevision < EarliestAvailableRevision()) {
		return {DiagnosticStatus::RevisionBeforeWindow, -1};
	}

	std::string sourceText;
	if (!ReconstructText(sourceRevision, sourceText)) {
		return {DiagnosticStatus::RevisionBeforeWindow, -1};
	}
	const std::vector<LineSpan> sourceLines =
		SplitLines(sourceText, document.GetLineEndTypesActive() == LineEndType::Unicode);

	struct SourceInterval {
		Sci::Position start = 0;
		Sci::Position end = 0;
		int id = 0;
		size_t index = 0;
	};
	std::vector<SourceInterval> intervals;
	intervals.reserve(diagnostics.size());

	for (size_t i = 0; i < diagnostics.size(); i++) {
		const Diagnostic &diagnostic = diagnostics[i];
		const DiagnosticResult result = [&]() -> DiagnosticResult {
			if (diagnostic.id <= 0) {
				return {DiagnosticStatus::InvalidIdentifier, static_cast<int>(i)};
			}
			if (diagnostic.line < 0 || diagnostic.line >= static_cast<Sci::Line>(sourceLines.size())) {
				return {DiagnosticStatus::InvalidLine, static_cast<int>(i)};
			}
			if (diagnostic.endLine < 0 || diagnostic.endLine >= static_cast<Sci::Line>(sourceLines.size())) {
				return {DiagnosticStatus::InvalidLine, static_cast<int>(i)};
			}
			ColumnResult startColumn = ColumnToByte(sourceText,
				sourceLines[static_cast<size_t>(diagnostic.line)], diagnostic.column);
			if (!startColumn.Ok()) {
				return {startColumn.status, static_cast<int>(i)};
			}
			ColumnResult endColumn = ColumnToByte(sourceText,
				sourceLines[static_cast<size_t>(diagnostic.endLine)], diagnostic.endColumn);
			if (!endColumn.Ok()) {
				return {endColumn.status, static_cast<int>(i)};
			}
			if (endColumn.byteOffset <= startColumn.byteOffset) {
				return {DiagnosticStatus::EmptyRange, static_cast<int>(i)};
			}
			return {};
		}();
		if (!result.Ok()) {
			return result;
		}
		SourceInterval interval;
		interval.start = ColumnToByte(sourceText,
			sourceLines[static_cast<size_t>(diagnostic.line)], diagnostic.column).byteOffset;
		interval.end = ColumnToByte(sourceText,
			sourceLines[static_cast<size_t>(diagnostic.endLine)], diagnostic.endColumn).byteOffset;
		interval.id = diagnostic.id;
		interval.index = i;
		intervals.push_back(interval);
	}

	// IDs must be unique within a provider's batch.
	for (size_t i = 0; i < intervals.size(); i++) {
		for (size_t j = 0; j < i; j++) {
			if (intervals[i].id == intervals[j].id) {
				return {DiagnosticStatus::DuplicateIdentifier, static_cast<int>(intervals[i].index)};
			}
		}
	}

	// Ranges must not overlap. Adjacent half-open ranges are allowed.
	std::vector<size_t> order(intervals.size());
	for (size_t i = 0; i < order.size(); i++) {
		order[i] = i;
	}
	std::sort(order.begin(), order.end(), [&intervals](size_t a, size_t b) noexcept {
		if (intervals[a].start != intervals[b].start) {
			return intervals[a].start < intervals[b].start;
		}
		return intervals[a].end < intervals[b].end;
	});
	for (size_t i = 1; i < order.size(); i++) {
		if (intervals[order[i]].start < intervals[order[i - 1]].end) {
			return {DiagnosticStatus::OverlappingRanges, static_cast<int>(intervals[order[i]].index)};
		}
	}

	// Map each interval from the source revision to the current document. An
	// entry invalidated by a later edit is dropped normally; the rest of the
	// batch still publishes.
	std::vector<LiveDiagnostic> survivors;
	survivors.reserve(intervals.size());
	for (const SourceInterval &interval : intervals) {
		Sci::Position start = interval.start;
		Sci::Position end = interval.end;
		bool alive = true;
		for (const TextDelta &delta : deltas) {
			if (delta.revision <= sourceRevision) {
				continue;
			}
			if (delta.insertion) {
				if (start < delta.position && delta.position < end) {
					alive = false;
					break;
				}
				if (start >= delta.position) {
					start += delta.length;
				}
				if (end > delta.position) {
					end += delta.length;
				}
			} else {
				if (delta.position < end && delta.position + delta.length > start) {
					alive = false;
					break;
				}
				if (start >= delta.position + delta.length) {
					start -= delta.length;
				}
				if (end >= delta.position + delta.length) {
					end -= delta.length;
				}
			}
		}
		if (alive) {
			LiveDiagnostic live;
			live.id = interval.id;
			live.start = start;
			live.end = end;
			survivors.push_back(live);
		}
	}

	ReplaceProviderIndicator(*provider, survivors);
	provider->live = std::move(survivors);
	provider->sequence = sequence;
	provider->hasPublished = true;
	provider->publishedRevision = sourceRevision;
	return {};
}

std::vector<Diagnostic> DiagnosticTracker::LiveDiagnostics(std::string_view providerName) const {
	std::vector<Diagnostic> result;
	const Provider *provider = FindProvider(providerName);
	if (!provider || !enabled) {
		return result;
	}
	result.reserve(provider->live.size());
	for (const LiveDiagnostic &live : provider->live) {
		const Sci::Position start = std::min(live.start, document.LengthNoExcept());
		const Sci::Position end = std::min(live.end, document.LengthNoExcept());
		const Sci::Line startLine = document.SciLineFromPosition(start);
		const Sci::Position startLinePosition = document.LineStart(startLine);
		const Sci::Line endLine = document.SciLineFromPosition(end);
		const Sci::Position endLinePosition = document.LineStart(endLine);
		Diagnostic diagnostic;
		diagnostic.id = live.id;
		diagnostic.line = startLine;
		diagnostic.column = document.CountUTF16(startLinePosition, start);
		diagnostic.endLine = endLine;
		diagnostic.endColumn = document.CountUTF16(endLinePosition, end);
		result.push_back(diagnostic);
	}
	std::sort(result.begin(), result.end(), [](const Diagnostic &a, const Diagnostic &b) noexcept {
		if (a.line != b.line) {
			return a.line < b.line;
		}
		if (a.column != b.column) {
			return a.column < b.column;
		}
		return a.id < b.id;
	});
	return result;
}
}
