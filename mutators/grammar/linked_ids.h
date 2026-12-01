/*
Linked-ID support for the Jackalope grammar generator.

Optional association mode (Grammar::SetLinkedIDs(true)) keeps same-id subtrees
that live inside ONE selected production rule instance in sync. An id is scoped
to the Rule that declares it: equal numeric ids in different rule instances
(or different Grammar objects) never bind to each other.

The public contract lives in task_support/linked_contract.md. This header
declares the two production entry points required by the task plus the
tree-level edit core shared with GrammarMutator and the versioned sample
codec used by Grammar::EncodeSample/DecodeSample.
*/

#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "grammar.h"
#include "../../sample.h"

// Version of the linked tree record suffix (the uint64 target-text prefix is
// unchanged from the legacy format).
#define LINKED_SAMPLE_FORMAT_VERSION 1u

// Normal linked samples are bounded to 1 MiB; DecodeSample rejects anything
// larger without publishing a tree.
#define LINKED_MAX_SAMPLE_BYTES (1u << 20)

// Validates a linked sample against grammar: delivery prefix, magic/version,
// exact grammar binding, rule-shape/production witnesses, ID group equality
// (same rule choices, structure and terminal bytes across peers) and
// text/tree consistency. Never modifies the sample. Returns true on success;
// on failure returns false and writes a non-empty diagnostic to *error when
// error is non-null.
bool ValidateLinkedSample(Grammar& grammar, const Sample& sample,
                          std::string* error);

// Replaces the node at destination_path in destination with an independent
// deep copy of the node at donor_path in donor, then propagates that exact
// edit to every link-corresponding peer in the destination tree's
// same-rule-ID closure (including nested groups via the transitive product
// of group remappings along the path). Destination and donor must be valid
// linked samples bound to the same grammar and the selected nodes must be
// SYMBOLTYPE with the same Symbol identity. On failure returns false with a
// non-empty reason and leaves destination byte-for-byte unchanged.
bool LinkedSplice(Grammar& grammar, Sample* destination,
                  const std::vector<size_t>& destination_path,
                  const Sample& donor,
                  const std::vector<size_t>& donor_path,
                  std::string* error);

// Tree-level variant of the splice edit. Operates on live owned trees (the
// GrammarMutator uses it so random Splice shares LinkedSplice's machinery).
// On failure the destination tree is not modified beyond what a successful
// validation would allow; callers working from Sample bytes decode a fresh
// tree and discard it on failure.
bool LinkedSpliceTree(Grammar& grammar,
                     Grammar::TreeNode* destination_root,
                     const std::vector<size_t>& destination_path,
                     const Grammar::TreeNode* donor_root,
                     const std::vector<size_t>& donor_path,
                     std::string* error);

// After the node at selected_path has been edited in place (its TreeNode
// object is reused), mirror the edited subtree (as independent deep copies)
// to every other path in its link closure. Used by ReplaceNode and the repeat
// editors after their in-place edit.
bool LinkedPropagateEdit(Grammar& grammar,
                         Grammar::TreeNode* root,
                         const std::vector<size_t>& selected_path,
                         std::string* error);

// Deep structural equality including production witnesses: two linked peer
// subtrees must share symbol identity, selected rule, ordered shape and
// terminal bytes. Equal rendered text alone is not enough.
bool LinkedSubtreesEqual(const Grammar::TreeNode* a,
                         const Grammar::TreeNode* b);

// Serialization hooks called by Grammar::EncodeSample/DecodeSample when
// linked mode is enabled.
void LinkedEncodeSample(Grammar& grammar, Grammar::TreeNode* tree,
                        Sample* sample);
Grammar::TreeNode* LinkedDecodeSample(Grammar& grammar,
                                       const unsigned char* data,
                                       size_t size, std::string* error);
