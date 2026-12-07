// Scintilla source code edit control
/** @file DiagnosticTracker.h
 ** Tracks late-arriving diagnostics and keeps their indicators mapped onto a Document.
 **
 ** The tracker is owned by a Document and can be shared by all views of that document.
 ** It is a C++-only helper: it does not implement or depend on any network protocol.
 **
 ** A provider is a client-owned source of diagnostics (for example a language server
 ** adapter). Each provider owns one indicator number exclusively. A batch is a list
 ** of diagnostics evaluated against a past revision of the document. The tracker
 ** interprets the ranges in that revision, maps them forward through the text deltas
 ** that have happened since, drops diagnostics that the edits invalidated, and
 ** replaces the provider's previously published set with the survivors.
 **
 ** Usage example:
 **
 **   Document doc(DocumentOption::Default);
 **   doc.InsertString(0, "a\xf0\x9f\x98\x80" "b\r\nc");
 **
 **   DiagnosticTracker *tracker = doc.GetDiagnosticTracker();
 **   if (!tracker->Enable().Ok()) { return; }
 **   tracker->RegisterProvider("checker", 7);
 **
 **   // A diagnostic for 'b': zero-based line 0, UTF-16 columns 3..4.
 **   std::vector<Diagnostic> found{ Diagnostic(101, 0, 3, 0, 4) };
 **   tracker->Publish("checker", 1, tracker->CurrentRevision(), found);
 **
 **   // Later work lands on an older revision after the user inserted "Q\n" at the
 **   // start. Publish it with the revision captured when work started; the tracker
 **   // maps it to line 1, columns 3..4 of the current document.
 **   tracker->Publish("checker", 2, oldRevision, lateResults);
 **
 **   // Current live set, expressed in current-document line/UTF-16 columns.
 **   const std::vector<Diagnostic> live = tracker->LiveDiagnostics("checker");
 **
 ** Failed operations return a DiagnosticResult and leave the published set, the
 ** indicators and the provider's last sequence untouched.
 */

#ifndef DIAGNOSTICTRACKER_H
#define DIAGNOSTICTRACKER_H

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ScintillaTypes.h"
#include "Position.h"

namespace Scintilla::Internal {

class Document;
class DocModification;

/// Revision of a document while a DiagnosticTracker has been enabled.
/// Revision 0 is the content at the moment Enable() succeeded.
using DiagnosticRevision = Sci::Position;

/// Per-provider sequence number supplied by the client. Must be strictly
/// increasing for each successful publish by that provider.
using DiagnosticSequence = int;

/// Number of most recent text deltas that can be replayed.
inline constexpr size_t DiagnosticHistoryLimit = 64;

/**
 * A diagnostic range in revision coordinates.
 *
 * The range is half-open: [line, column) at the start to [endLine, endColumn) at
 * the end. Lines are zero based. Columns count UTF-16 code units from the line
 * start, so a supplementary character (encoded as four UTF-8 bytes) occupies two
 * columns. Columns that fall between the two halves of a surrogate pair are
 * rejected.
 *
 * The id is a positive integer and is also used as the indicator value so queries
 * through the normal Scintilla indicator APIs return the diagnostic id.
 */
struct Diagnostic {
	int id = 0;
	Sci::Line line = 0;
	Sci::Position column = 0;
	Sci::Line endLine = 0;
	Sci::Position endColumn = 0;

	Diagnostic() noexcept = default;
	Diagnostic(int id_, Sci::Line line_, Sci::Position column_,
		Sci::Line endLine_, Sci::Position endColumn_) noexcept :
		id(id_), line(line_), column(column_),
		endLine(endLine_), endColumn(endColumn_) {
	}
};

/// Outcome of an operation on a DiagnosticTracker.
enum class DiagnosticStatus {
	Ok = 0,
	NotEnabled,
	UnsupportedEncoding,
	ProviderAlreadyRegistered,
	ProviderNotFound,
	InvalidIndicator,
	IndicatorAlreadyUsed,
	SequenceNotIncreasing,
	RevisionBeforeWindow,
	RevisionInFuture,
	InvalidLine,
	InvalidColumn,
	ColumnSplitsSurrogatePair,
	EmptyRange,
	InvalidIdentifier,
	DuplicateIdentifier,
	OverlappingRanges,
};

/**
 * Result of an operation. For validation failures that concern one diagnostic,
 * index names the offending entry in the submitted list (negative otherwise).
 */
struct DiagnosticResult {
	DiagnosticStatus status = DiagnosticStatus::Ok;
	int index = -1;

	constexpr bool Ok() const noexcept {
		return status == DiagnosticStatus::Ok;
	}
	constexpr explicit operator bool() const noexcept {
		return Ok();
	}
};

const char *DiagnosticStatusText(DiagnosticStatus status) noexcept;

/**
 * DiagnosticTracker tracks text revisions, maps diagnostics published against
 * past revisions onto the current document and maintains real indicator decorations.
 *
 * Document calls the package-private ObserveModification hook from NotifyModified
 * after the document text and Scintilla's own decoration ranges have been updated
 * but before DocWatchers are notified. This guarantees that watchers observing
 * InsertText/DeleteText see the revision, live diagnostics and indicator values
 * for the completed delta regardless of watcher registration order. BeforeInsert
 * and BeforeDelete notifications still observe the pre-modification state.
 */
class DiagnosticTracker {
public:
	explicit DiagnosticTracker(Document &document) noexcept;
	~DiagnosticTracker();

	// Not copyable or movable: the owning Document references this instance.
	DiagnosticTracker(const DiagnosticTracker &) = delete;
	DiagnosticTracker(DiagnosticTracker &&) = delete;
	DiagnosticTracker &operator=(const DiagnosticTracker &) = delete;
	DiagnosticTracker &operator=(DiagnosticTracker &&) = delete;

	/// Start tracking. On success the current content is revision 0 and all
	/// previous tracking state is discarded. Calling Enable() while already
	/// enabled is a no-op. Only UTF-8 documents are supported.
	DiagnosticResult Enable();

	/// Stop tracking, clear the published diagnostics and release every provider's
	/// indicator. Decorations belonging to other indicators are not touched.
	void Disable();

	[[nodiscard]] bool Enabled() const noexcept;

	/// Revision of the current document content. 0 while disabled.
	[[nodiscard]] DiagnosticRevision CurrentRevision() const noexcept;

	/// Oldest revision that can still be replayed. Publishing against an older
	/// revision is rejected with RevisionBeforeWindow.
	[[nodiscard]] DiagnosticRevision EarliestAvailableRevision() const noexcept;

	// Provider management.

	/// Register a provider and its exclusive indicator number.
	DiagnosticResult RegisterProvider(std::string_view providerName, int indicator);
	/// Remove a provider and release its indicator. Returns false if not found.
	bool UnregisterProvider(std::string_view providerName);
	[[nodiscard]] bool HasProvider(std::string_view providerName) const noexcept;
	[[nodiscard]] std::optional<int> IndicatorForProvider(std::string_view providerName) const;

	// Publishing.

	/// Publish a batch for a provider.
	///
	/// sourceRevision is the revision the diagnostic ranges refer to. It must be
	/// in [EarliestAvailableRevision(), CurrentRevision()]. sequence must be
	/// greater than this provider's last successful sequence.
	///
	/// Diagnostics whose ranges were touched by edits since sourceRevision are
	/// dropped normally; the remaining entries become the provider's complete
	/// live set. An empty list is a valid clear.
	DiagnosticResult Publish(std::string_view providerName,
		DiagnosticSequence sequence,
		DiagnosticRevision sourceRevision,
		const std::vector<Diagnostic> &diagnostics);

	/// Current live diagnostics for a provider, expressed in line/UTF-16 column
	/// coordinates of the current revision. Empty if disabled or unknown.
	[[nodiscard]] std::vector<Diagnostic> LiveDiagnostics(std::string_view providerName) const;

private:
	friend class Document;

	struct LiveDiagnostic {
		int id = 0;
		Sci::Position start = 0;
		Sci::Position end = 0;
		bool operator==(const LiveDiagnostic &other) const noexcept {
			return id == other.id && start == other.start && end == other.end;
		}
		bool operator!=(const LiveDiagnostic &other) const noexcept {
			return !(*this == other);
		}
	};

	struct Provider {
		std::string name;
		int indicator = 0;
		DiagnosticSequence sequence = 0;
		bool hasPublished = false;
		DiagnosticRevision publishedRevision = 0;
		// True once the tracker has painted this indicator, so release only
		// touches decorations the tracker itself created.
		bool indicatorInUse = false;
		std::vector<LiveDiagnostic> live;
	};

	struct TextDelta {
		DiagnosticRevision revision = 0;
		bool insertion = false;
		Sci::Position position = 0;
		Sci::Position length = 0;
		std::string text;
		bool replayable = false;
	};

	// Called by Document::NotifyModified after the text change has landed and
	// Scintilla's decoration ranges have been migrated, before watchers run.
	void ObserveModification(const DocModification &modification);

	[[nodiscard]] Provider *FindProvider(std::string_view providerName) noexcept;
	[[nodiscard]] const Provider *FindProvider(std::string_view providerName) const noexcept;

	[[nodiscard]] std::string CurrentText() const;
	[[nodiscard]] bool ReconstructText(DiagnosticRevision revision, std::string &text) const;

	void AppendDelta(bool insertion, Sci::Position position, Sci::Position length,
		std::string_view text, bool replayable);
	void ApplyDeltaToLive(const TextDelta &delta);
	void FillIndicatorRange(int indicator, Sci::Position start, Sci::Position end, int value);
	void ClearProviderIndicator(const Provider &provider);
	void ReplaceProviderIndicator(Provider &provider,
		const std::vector<LiveDiagnostic> &replacement);
	void SyncProviderIndicator(const Provider &provider,
		const std::vector<LiveDiagnostic> &replacement);

	Document &document;
	bool enabled = false;
	DiagnosticRevision revision = 0;
	std::vector<TextDelta> deltas;	// ascending revision order, at most DiagnosticHistoryLimit

	std::vector<Provider> providers;

	// Text removed by BeforeDelete, captured before the delete happens. Delete
	// notifications may not carry the old text when undo collection is disabled.
	std::string pendingDeleteText;
	Sci::Position pendingDeletePosition = 0;
	Sci::Position pendingDeleteLength = 0;
	bool pendingDeleteValid = false;
};

}

#endif
