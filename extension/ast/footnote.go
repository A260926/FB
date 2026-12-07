package ast

import (
	gast "github.com/yuin/goldmark/v2/ast"
	"github.com/yuin/goldmark/v2/text"
)

// A FootnoteReference struct represents a reference to a footnote definition
// in Markdown (PHP Markdown Extra) text.
type FootnoteReference struct {
	gast.BaseInline

	// Label is the label of the footnote reference (e.g. "1" for [^1]).
	Label text.SingleLineValue

	// Index is the display index of the referenced FootnoteDefinition.
	// This is set by the footnote inline parser after the reference is
	// registered via Footnotes.AddReference.
	Index int

	// RefIndex is the position of this reference among all references
	// to the same FootnoteDefinition (0-based).
	RefIndex int

	// AnchorID, when non-empty, is the stable DOM anchor id of this
	// reference. It is used as the id of the reference element and as the
	// target of the matching backlink. Footnote sessions set this value to
	// keep the identity of existing references stable across edits.
	AnchorID string
}

// Dump implements Node.Dump.
func (n *FootnoteReference) Dump(_ []byte) *gast.NodeDump {
	return gast.NewNodeDump(n, map[string]any{
		"Label":    n.Label,
		"Index":    n.Index,
		"RefIndex": n.RefIndex,
	})
}

// KindFootnoteReference is a NodeKind of the FootnoteReference node.
var KindFootnoteReference = gast.NewNodeKind("FootnoteReference")

// Kind implements Node.Kind.
func (n *FootnoteReference) Kind() gast.NodeKind {
	return KindFootnoteReference
}

// NewFootnoteReference returns a new FootnoteReference node.
func NewFootnoteReference(label text.SingleLineValue) *FootnoteReference {
	n := &FootnoteReference{
		Label:    label,
		Index:    -1,
		RefIndex: -1,
	}
	n.Init(n)
	return n
}

// A FootnoteDefinition struct represents a footnote definition
// in Markdown (PHP Markdown Extra) text.
type FootnoteDefinition struct {
	gast.BaseBlock

	// Label is the label of the footnote definition (e.g. "1" for [^1]: ...).
	Label text.SingleLineValue
}

// Dump implements Node.Dump.
func (n *FootnoteDefinition) Dump(_ []byte) *gast.NodeDump {
	return gast.NewNodeDump(n, map[string]any{
		"Label": n.Label,
	})
}

// KindFootnoteDefinition is a NodeKind of the FootnoteDefinition node.
var KindFootnoteDefinition = gast.NewNodeKind("FootnoteDefinition")

// Kind implements Node.Kind.
func (n *FootnoteDefinition) Kind() gast.NodeKind {
	return KindFootnoteDefinition
}

// NewFootnoteDefinition returns a new FootnoteDefinition node.
func NewFootnoteDefinition(label text.SingleLineValue) *FootnoteDefinition {
	n := &FootnoteDefinition{
		Label: label,
	}
	n.Init(n)
	return n
}
