/*
Implementation of linked-ID sample validation and closure-aware splicing.

See linked_ids.h and task_support/linked_contract.md for the contract. The
serialized linked sample keeps the legacy delivery prefix
(uint64 target-text length + raw target bytes) and replaces the tree suffix
with a versioned record that carries the exact grammar binding, per-node
production witnesses, ordered children and everything needed to validate
rule shapes and ID group scopes.
*/

#include "linked_ids.h"
#include "grammarmutator.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

const unsigned char kMagic[4] = {'L', 'I', 'N', 'K'};

void SetError(std::string* error, const std::string& message) {
  if (error && error->empty()) *error = message;
}

// ---- little-endian byte writer/reader (no host endianness assumptions) ----

class Writer {
public:
  std::vector<unsigned char> bytes;

  void WriteU8(unsigned value) {
    bytes.push_back(static_cast<unsigned char>(value & 0xffu));
  }
  void WriteU32(uint32_t value) {
    for (int i = 0; i < 4; ++i)
      bytes.push_back(static_cast<unsigned char>((value >> (8 * i)) & 0xffu));
  }
  void WriteU64(uint64_t value) {
    for (int i = 0; i < 8; ++i)
      bytes.push_back(static_cast<unsigned char>((value >> (8 * i)) & 0xffULL));
  }
  void WriteString(const std::string& value) {
    WriteU64(static_cast<uint64_t>(value.size()));
    bytes.insert(bytes.end(), value.data(), value.data() + value.size());
  }
  void WriteRaw(const void* data, size_t size) {
    const unsigned char* p = static_cast<const unsigned char*>(data);
    bytes.insert(bytes.end(), p, p + size);
  }
};

class Reader {
public:
  Reader(const unsigned char* data, size_t size) : data_(data), size_(size) {}

  bool ReadU8(unsigned* value) {
    if (pos_ + 1 > size_) return false;
    *value = data_[pos_++];
    return true;
  }
  bool ReadU32(uint32_t* value) {
    if (pos_ + 4 > size_) return false;
    *value = static_cast<uint32_t>(data_[pos_])
           | (static_cast<uint32_t>(data_[pos_ + 1]) << 8)
           | (static_cast<uint32_t>(data_[pos_ + 2]) << 16)
           | (static_cast<uint32_t>(data_[pos_ + 3]) << 24);
    pos_ += 4;
    return true;
  }
  bool ReadU64(uint64_t* value) {
    if (pos_ + 8 > size_) return false;
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i)
      v |= static_cast<uint64_t>(data_[pos_ + i]) << (8 * i);
    *value = v;
    pos_ += 8;
    return true;
  }
  bool ReadString(std::string* value) {
    uint64_t length = 0;
    if (!ReadU64(&length)) return false;
    if (length > size_ - pos_) return false;
    value->assign(reinterpret_cast<const char*>(data_ + pos_),
                  static_cast<size_t>(length));
    pos_ += static_cast<size_t>(length);
    return true;
  }
  bool ReadRaw(size_t length, const unsigned char** out) {
    if (length > size_ - pos_) return false;
    *out = data_ + pos_;
    pos_ += length;
    return true;
  }
  size_t Position() const { return pos_; }
  size_t Remaining() const { return size_ - pos_; }

private:
  const unsigned char* data_;
  size_t size_;
  size_t pos_ = 0;
};

// ---- tree (de)serialization with production witnesses ----------------------

void EncodeNode(const Grammar::TreeNode* node, Writer& writer) {
  writer.WriteU8(static_cast<unsigned>(node->type));
  if (node->type == Grammar::STRINGTYPE) {
    writer.WriteString(*node->string);
    return;
  }
  writer.WriteString(node->symbol->name);
  writer.WriteU32(static_cast<uint32_t>(static_cast<int32_t>(node->production)));
  writer.WriteU64(static_cast<uint64_t>(node->children.size()));
  for (const Grammar::TreeNode* child : node->children)
    EncodeNode(child, writer);
}

Grammar::TreeNode* DecodeNode(Reader& reader, Grammar& grammar, int depth,
                              std::string* error) {
  if (depth > MAX_DEPTH) {
    SetError(error, "linked tree depth exceeds MAX_DEPTH (100)");
    return nullptr;
  }
  unsigned type_byte = 0;
  if (!reader.ReadU8(&type_byte)) {
    SetError(error, "truncated linked tree node type");
    return nullptr;
  }
  if (type_byte != Grammar::STRINGTYPE && type_byte != Grammar::SYMBOLTYPE) {
    SetError(error, "invalid linked tree node type byte");
    return nullptr;
  }

  Grammar::TreeNode* node = new Grammar::TreeNode();
  node->type = static_cast<Grammar::NodeType>(type_byte);

  if (node->type == Grammar::STRINGTYPE) {
    std::string value;
    if (!reader.ReadString(&value)) {
      delete node;
      SetError(error, "truncated linked string node");
      return nullptr;
    }
    node->string = grammar.InternString(value);
    return node;
  }

  std::string symbol_name;
  if (!reader.ReadString(&symbol_name)) {
    delete node;
    SetError(error, "truncated linked symbol name");
    return nullptr;
  }
  Grammar::Symbol* symbol = grammar.GetSymbol(symbol_name);
  if (!symbol) {
    delete node;
    SetError(error, "linked tree references unknown symbol: " + symbol_name);
    return nullptr;
  }
  node->symbol = symbol;

  uint32_t production_raw = 0;
  if (!reader.ReadU32(&production_raw)) {
    delete node;
    SetError(error, "truncated production witness");
    return nullptr;
  }
  node->production = static_cast<int32_t>(production_raw);

  uint64_t child_count = 0;
  if (!reader.ReadU64(&child_count)) {
    delete node;
    SetError(error, "truncated child count");
    return nullptr;
  }
  for (uint64_t i = 0; i < child_count; ++i) {
    Grammar::TreeNode* child = DecodeNode(reader, grammar, depth + 1, error);
    if (!child) {
      delete node;
      return nullptr;
    }
    node->children.push_back(child);
  }
  return node;
}

// ---- validation -------------------------------------------------------------

// Checks every witnessed node against the exact Rule it claims: child count
// and each part's kind/constant bytes/symbol identity must match. Repeat nodes
// carry no production and their children must be expansions of the repeat
// target symbol.
bool ValidateRuleShapes(Grammar::TreeNode* node, std::string* error) {
  if (!node) {
    SetError(error, "null tree node");
    return false;
  }
  if (node->type == Grammar::STRINGTYPE) {
    if (!node->string) {
      SetError(error, "string node has no bytes");
      return false;
    }
    return true;
  }
  if (!node->symbol) {
    SetError(error, "symbol node has no Symbol identity");
    return false;
  }

  Grammar::Symbol* symbol = node->symbol;
  if (symbol->repeat) {
    if (node->production != -1) {
      SetError(error, "repeat symbol node carries a production witness");
      return false;
    }
    for (Grammar::TreeNode* child : node->children) {
      if (child->type != Grammar::SYMBOLTYPE || child->symbol != symbol->repeat_symbol) {
        SetError(error, "repeat child does not expand the repeat target symbol");
        return false;
      }
      if (!ValidateRuleShapes(child, error)) return false;
    }
    return true;
  }

  if (node->production < 0 ||
      static_cast<size_t>(node->production) >= symbol->generators.size()) {
    SetError(error, "production witness index is out of rule order range");
    return false;
  }
  const Grammar::Rule& rule = symbol->generators[node->production];
  if (node->children.size() != rule.parts.size()) {
    SetError(error, "rule shape mismatch: child count does not match selected rule");
    return false;
  }

  for (size_t i = 0; i < rule.parts.size(); ++i) {
    const Grammar::RulePart& part = rule.parts[i];
    Grammar::TreeNode* child = node->children[i];
    if (!child) {
      SetError(error, "rule shape mismatch: missing child");
      return false;
    }
    if (part.type == Grammar::STRINGTYPE) {
      if (child->type != Grammar::STRINGTYPE || !child->string ||
          *child->string != part.value) {
        SetError(error, "rule shape mismatch: RHS constant bytes differ at part " +
                 std::to_string(i));
        return false;
      }
    } else {
      if (child->type != Grammar::SYMBOLTYPE || child->symbol != part.symbol) {
        SetError(error, "rule shape mismatch: symbol identity differs at part " +
                 std::to_string(i));
        return false;
      }
      if (!ValidateRuleShapes(child, error)) return false;
    }
  }
  return true;
}

bool ValidateLinkGroups(Grammar::TreeNode* node, std::string* error) {
  if (node->type == Grammar::SYMBOLTYPE && node->symbol &&
      !node->symbol->repeat && node->production >= 0 &&
      static_cast<size_t>(node->production) < node->symbol->generators.size()) {
    const Grammar::Rule& rule = node->symbol->generators[node->production];
    std::map<int, std::vector<size_t> > groups;
    for (size_t i = 0; i < rule.parts.size(); ++i) {
      const Grammar::RulePart& part = rule.parts[i];
      if (part.type == Grammar::SYMBOLTYPE && part.id > 0)
        groups[part.id].push_back(i);
    }
    for (const auto& group : groups) {
      const std::vector<size_t>& indices = group.second;
      if (indices.size() < 2) continue;
      const Grammar::TreeNode* first = node->children[indices[0]];
      for (size_t k = 1; k < indices.size(); ++k) {
        if (!LinkedSubtreesEqual(first, node->children[indices[k]])) {
          SetError(error, "linked id group " + std::to_string(group.first) +
                   " has peer subtrees with different rule choices, structure "
                   "or terminal bytes");
          return false;
        }
      }
    }
  }
  for (Grammar::TreeNode* child : node->children) {
    if (!ValidateLinkGroups(child, error)) return false;
  }
  return true;
}

}  // namespace

bool LinkedSubtreesEqual(const Grammar::TreeNode* a,
                         const Grammar::TreeNode* b) {
  if (a == b) return true;
  if (!a || !b) return false;
  if (a->type != b->type) return false;
  if (a->type == Grammar::STRINGTYPE) {
    return a->string && b->string && *a->string == *b->string;
  }
  if (a->symbol != b->symbol) return false;
  if (a->production != b->production) return false;
  if (a->children.size() != b->children.size()) return false;
  for (size_t i = 0; i < a->children.size(); ++i) {
    if (!LinkedSubtreesEqual(a->children[i], b->children[i])) return false;
  }
  return true;
}

// ---- public codec entry points ----------------------------------------------

void LinkedEncodeSample(Grammar& grammar, Grammar::TreeNode* tree,
                        Sample* sample) {
  if (!tree || !sample) throw std::invalid_argument("linked encode: null argument");

  std::string delivered_text;
  grammar.ToString(tree, delivered_text);

  Writer writer;
  // Unchanged delivery prefix: uint64 little-endian length + target bytes.
  writer.WriteU64(static_cast<uint64_t>(delivered_text.size()));
  writer.WriteRaw(delivered_text.data(), delivered_text.size());

  // Versioned tree record.
  writer.WriteRaw(kMagic, sizeof(kMagic));
  writer.WriteU32(LINKED_SAMPLE_FORMAT_VERSION);
  const std::string binding = grammar.LinkedBindingFingerprint();
  writer.WriteString(binding);
  EncodeNode(tree, writer);

  if (writer.bytes.size() > LINKED_MAX_SAMPLE_BYTES) {
    throw std::runtime_error("linked sample encoding exceeds the 1 MiB limit");
  }
  // Sample::Init is the first mutation of the destination; the complete record
  // is built above so a failure throws before the output Sample changes.
  sample->Init(reinterpret_cast<const char*>(writer.bytes.data()),
               writer.bytes.size());
}

Grammar::TreeNode* LinkedDecodeSample(Grammar& grammar,
                                      const unsigned char* data,
                                      size_t size, std::string* error) {
  std::string local_error;
  std::string* err = error ? error : &local_error;

  if (!data || size < 8) {
    SetError(err, "linked sample is too short for the delivery prefix");
    return nullptr;
  }
  if (size > LINKED_MAX_SAMPLE_BYTES) {
    SetError(err, "linked sample exceeds the 1 MiB sample limit");
    return nullptr;
  }

  Reader reader(data, size);
  uint64_t text_length = 0;
  if (!reader.ReadU64(&text_length)) {
    SetError(err, "truncated delivery text length prefix");
    return nullptr;
  }
  if (text_length > reader.Remaining()) {
    SetError(err, "delivery text length exceeds sample bounds");
    return nullptr;
  }
  const unsigned char* text_bytes = nullptr;
  if (!reader.ReadRaw(static_cast<size_t>(text_length), &text_bytes)) {
    SetError(err, "truncated delivery text");
    return nullptr;
  }
  std::string delivered_text(reinterpret_cast<const char*>(text_bytes),
                             static_cast<size_t>(text_length));

  const unsigned char* magic = nullptr;
  if (!reader.ReadRaw(sizeof(kMagic), &magic) ||
      std::memcmp(magic, kMagic, sizeof(kMagic)) != 0) {
    SetError(err, "not a versioned linked sample (missing LINK magic)");
    return nullptr;
  }
  uint32_t version = 0;
  if (!reader.ReadU32(&version)) {
    SetError(err, "truncated linked format version");
    return nullptr;
  }
  if (version != LINKED_SAMPLE_FORMAT_VERSION) {
    SetError(err, "unsupported linked sample format version");
    return nullptr;
  }

  std::string stored_binding;
  if (!reader.ReadString(&stored_binding)) {
    SetError(err, "truncated grammar binding record");
    return nullptr;
  }
  const std::string current_binding = grammar.LinkedBindingFingerprint();
  if (stored_binding != current_binding) {
    SetError(err, "linked sample grammar binding does not match the loaded grammar");
    return nullptr;
  }

  Grammar::TreeNode* tree = DecodeNode(reader, grammar, 0, err);
  if (!tree) return nullptr;

  if (reader.Remaining() != 0) {
    delete tree;
    SetError(err, "trailing bytes after linked tree record");
    return nullptr;
  }

  if (!ValidateRuleShapes(tree, err) || !ValidateLinkGroups(tree, err)) {
    delete tree;
    return nullptr;
  }

  std::string tree_text;
  grammar.ToString(tree, tree_text);
  if (tree_text != delivered_text) {
    delete tree;
    SetError(err, "delivery prefix text does not match the encoded tree");
    return nullptr;
  }

  return tree;
}

bool ValidateLinkedSample(Grammar& grammar, const Sample& sample,
                          std::string* error) {
  if (error) error->clear();
  Grammar::TreeNode* tree = LinkedDecodeSample(
      grammar, reinterpret_cast<const unsigned char*>(sample.bytes),
      sample.size, error);
  if (!tree) return false;
  delete tree;
  return true;
}

// ---- paths and link closure -------------------------------------------------

namespace {

Grammar::TreeNode* ResolvePath(Grammar::TreeNode* root,
                               const std::vector<size_t>& path,
                               std::string* error) {
  Grammar::TreeNode* current = root;
  for (size_t i = 0; i < path.size(); ++i) {
    if (!current) {
      SetError(error, "cannot resolve path through null node");
      return nullptr;
    }
    if (path[i] >= current->children.size()) {
      SetError(error, "splice path index is out of range");
      return nullptr;
    }
    current = current->children[path[i]];
  }
  return current;
}

const Grammar::TreeNode* ResolvePathConst(const Grammar::TreeNode* root,
                                          const std::vector<size_t>& path,
                                          std::string* error) {
  const Grammar::TreeNode* current = root;
  for (size_t i = 0; i < path.size(); ++i) {
    if (!current) {
      SetError(error, "cannot resolve donor path through null node");
      return nullptr;
    }
    if (path[i] >= current->children.size()) {
      SetError(error, "donor path index is out of range");
      return nullptr;
    }
    current = current->children[path[i]];
  }
  return current;
}

// All paths of the same length as path obtained by remapping each step whose
// child part carries an id to every sibling index sharing that id in the
// parent rule. Steps through repeat nodes or ungrouped parts are singleton.
// The product over levels is the transitive closure across nested groups.
std::vector<std::vector<size_t> > LinkClosurePaths(
    Grammar& grammar, Grammar::TreeNode* root,
    const std::vector<size_t>& path) {
  (void)grammar;  // group metadata is read from the witnessed tree/grammar nodes
  std::vector<std::vector<size_t> > prefixes(1, std::vector<size_t>());

  for (size_t level = 0; level < path.size(); ++level) {
    std::vector<size_t> original_prefix(path.begin(), path.begin() + level);
    Grammar::TreeNode* parent = ResolvePath(root, original_prefix, nullptr);

    std::vector<size_t> alternatives;
    size_t step = path[level];
    int group_id = 0;
    const Grammar::Rule* rule = nullptr;
    if (parent && parent->type == Grammar::SYMBOLTYPE && parent->symbol &&
        !parent->symbol->repeat && parent->production >= 0 &&
        static_cast<size_t>(parent->production) <
            parent->symbol->generators.size()) {
      rule = &parent->symbol->generators[parent->production];
      if (step < rule->parts.size() &&
          rule->parts[step].type == Grammar::SYMBOLTYPE &&
          rule->parts[step].id > 0) {
        group_id = rule->parts[step].id;
      }
    }
    if (group_id != 0 && rule) {
      for (size_t i = 0; i < rule->parts.size(); ++i) {
        const Grammar::RulePart& part = rule->parts[i];
        if (part.type == Grammar::SYMBOLTYPE && part.id == group_id)
          alternatives.push_back(i);
      }
    } else {
      alternatives.push_back(step);
    }

    std::vector<std::vector<size_t> > next;
    next.reserve(prefixes.size() * alternatives.size());
    for (const std::vector<size_t>& prefix : prefixes) {
      for (size_t alt : alternatives) {
        std::vector<size_t> extended = prefix;
        extended.push_back(alt);
        next.push_back(extended);
      }
    }
    prefixes.swap(next);
  }

  return prefixes;
}

}  // namespace

bool LinkedPropagateEdit(Grammar& grammar, Grammar::TreeNode* root,
                         const std::vector<size_t>& selected_path,
                         std::string* error) {
  if (!root) {
    SetError(error, "linked propagation received null root");
    return false;
  }
  std::vector<std::vector<size_t> > closure =
      LinkClosurePaths(grammar, root, selected_path);
  Grammar::TreeNode* edited = ResolvePath(root, selected_path, error);
  if (!edited) return false;

  for (const std::vector<size_t>& peer_path : closure) {
    if (peer_path == selected_path) continue;
    Grammar::TreeNode* peer = ResolvePath(root, peer_path, error);
    if (!peer) return false;
    if (peer->type != edited->type || peer->symbol != edited->symbol) {
      SetError(error, "linked closure peer has a different Symbol identity");
      return false;
    }
    // Independent owned copy of the exact edited subtree.
    Grammar::TreeNode* copy = new Grammar::TreeNode(*edited);
    peer->Replace(copy);
  }
  return true;
}

bool LinkedSpliceTree(Grammar& grammar,
                       Grammar::TreeNode* destination_root,
                       const std::vector<size_t>& destination_path,
                       const Grammar::TreeNode* donor_root,
                       const std::vector<size_t>& donor_path,
                       std::string* error) {
  if (error) error->clear();
  if (!destination_root || !donor_root) {
    SetError(error, "linked splice received a null tree root");
    return false;
  }

  Grammar::TreeNode* destination_node =
      ResolvePath(destination_root, destination_path, error);
  const Grammar::TreeNode* donor_node =
      ResolvePathConst(donor_root, donor_path, error);
  if (!destination_node || !donor_node) {
    if (error && error->empty()) *error = "linked splice path not found";
    return false;
  }
  if (destination_node->type != Grammar::SYMBOLTYPE ||
      donor_node->type != Grammar::SYMBOLTYPE) {
    SetError(error, "linked splice source and destination must be SYMBOLTYPE nodes");
    return false;
  }
  if (destination_node->symbol != donor_node->symbol) {
    SetError(error, "linked splice requires the same Symbol identity on both nodes");
    return false;
  }

  // Apply the selected edit: replace the selected destination node with an
  // independent deep copy of the donor node.
  Grammar::TreeNode* payload = new Grammar::TreeNode(*donor_node);
  destination_node->Replace(payload);

  // Propagate that exact edit through the transitive ID closure.
  return LinkedPropagateEdit(grammar, destination_root, destination_path, error);
}

bool LinkedSplice(Grammar& grammar, Sample* destination,
                  const std::vector<size_t>& destination_path,
                  const Sample& donor,
                  const std::vector<size_t>& donor_path,
                  std::string* error) {
  if (error) error->clear();
  if (!destination) {
    SetError(error, "LinkedSplice destination sample is null");
    return false;
  }

  std::string destination_error;
  Grammar::TreeNode* destination_tree = LinkedDecodeSample(
      grammar, reinterpret_cast<const unsigned char*>(destination->bytes),
      destination->size, &destination_error);
  if (!destination_tree) {
    SetError(error, "destination is not a valid linked sample: " + destination_error);
    return false;
  }

  std::string donor_error;
  Grammar::TreeNode* donor_tree = LinkedDecodeSample(
      grammar, reinterpret_cast<const unsigned char*>(donor.bytes),
      donor.size, &donor_error);
  if (!donor_tree) {
    delete destination_tree;
    SetError(error, "donor is not a valid linked sample: " + donor_error);
    return false;
  }

  bool ok = LinkedSpliceTree(grammar, destination_tree, destination_path,
                             donor_tree, donor_path, error);
  delete donor_tree;
  if (!ok) {
    // The working tree is discarded; the destination Sample was never touched.
    delete destination_tree;
    return false;
  }

  try {
    LinkedEncodeSample(grammar, destination_tree, destination);
  } catch (const std::exception& ex) {
    delete destination_tree;
    SetError(error, std::string("linked re-encode failed: ") + ex.what());
    return false;
  }
  delete destination_tree;
  return true;
}

// Install the linked codec and edit hooks into the always-linked core. This
// translation unit is only part of the target consumer/test links; the fixed
// loose baseline link does not include it and therefore keeps the null hooks
// and the original legacy behavior.
namespace {

struct LinkedRuntimeRegistrar {
  LinkedRuntimeRegistrar() {
    Grammar::RegisterLinkedCodec(&LinkedEncodeSample, &LinkedDecodeSample);
    GrammarMutator::LinkedHooks mutator_hooks;
    mutator_hooks.propagate_edit = &LinkedPropagateEdit;
    mutator_hooks.splice_tree = &LinkedSpliceTree;
    GrammarMutator::SetLinkedHooks(mutator_hooks);
  }
};

static LinkedRuntimeRegistrar linked_runtime_registrar;

}  // namespace
