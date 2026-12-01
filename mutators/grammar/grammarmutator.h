#pragma once

#include "../../mutator.h"
#include "../../mutex.h"
#include "grammar.h"

// The mutator context for Grammar mutator
// is the tree structure of the current sample
class GrammarMutatorContext : public MutatorSampleContext {
public:
  GrammarMutatorContext(Sample* sample, Grammar* grammar);

  Grammar::TreeNode* tree;
};

class GrammarMutator : public Mutator {
public:
  // Mutator interface method
  GrammarMutator(Grammar* grammar, double mutation_falloff) :
    grammar(grammar), mutation_falloff(mutation_falloff)
    { }

  // Linked-ID edit hooks, installed by linked_ids.cpp at startup via
  // SetLinkedHooks. The loose baseline build does not link linked_ids.cpp;
  // the table stays null there and linked mode is never enabled, so the
  // legacy mutation paths are byte-for-byte unchanged.
  struct LinkedHooks {
    bool (*propagate_edit)(Grammar& grammar, Grammar::TreeNode* root,
                           const std::vector<size_t>& selected_path,
                           std::string* error);
    bool (*splice_tree)(Grammar& grammar, Grammar::TreeNode* destination_root,
                        const std::vector<size_t>& destination_path,
                        const Grammar::TreeNode* donor_root,
                        const std::vector<size_t>& donor_path,
                        std::string* error);
  };
  static void SetLinkedHooks(const LinkedHooks& hooks);

  bool CanGenerateSample() override { return true; }
  bool GenerateSample(Sample* sample, PRNG* prng) override;
  void InitRound(Sample* input_sample, MutatorSampleContext* context) override;
  bool Mutate(Sample* inout_sample, PRNG* prng, std::vector<Sample*>& all_samples) override;
  MutatorSampleContext* CreateSampleContext(Sample* sample) override;

protected:
  // MUTATORS:

  // 1) Re-generates a random node
  int ReplaceNode(Grammar::TreeNode* tree, PRNG* prng);

  // 2) Replaces a node from the current sample
  //    With an equivalent node from another sample
  int Splice(Grammar::TreeNode* tree, PRNG* prng);

  // 3) Selects a <repeat> node from the current sample
  //    and adds/potentially removes children from it
  int RepeatMutator(Grammar::TreeNode* tree, PRNG* prng);

  // 4) Selects a <repeat> node from the current sample
  //    and a similar <repeat> node from another sample.
  //    Mixes children from the other node into the current node.
  int RepeatSplice(Grammar::TreeNode* tree, PRNG* prng);

  // repeately attempts to generate a tree until an attempt is successful
  Grammar::TreeNode* GenerateTreeNoFail(Grammar::Symbol* symbol, PRNG* prng);
  Grammar::TreeNode* GenerateTreeNoFail(const char *symbol, PRNG* prng);

  Grammar::TreeNode* current_sample;

  struct MutationCandidate {
    Grammar::TreeNode* node;
    int depth;
    double p;
    // Zero-based TreeNode.children path from the root of the tree that was
    // scanned (empty for the root). Used by linked-ID propagation to locate
    // the selected edit inside its rule-instance closure.
    std::vector<size_t> path;
  };

  // list of candidatate tree nodes for mutation
  // allocated here to avoid allocaing for each iteration
  std::vector<MutationCandidate> candidates;
  std::vector<MutationCandidate> splice_candidates;
  std::vector<MutationCandidate> repeat_candidates;

  // creates a list of mutation candidates based on params
  double GetMutationCandidates(std::vector<MutationCandidate>& candidates, Grammar::TreeNode* node, Grammar::Symbol* filter, int depth, int maxdepth, double p, bool just_repeat = false, const std::vector<size_t>& path = std::vector<size_t>());

  // selects a node to mutate from a list of candidates based on candidate probability
  MutationCandidate* GetNodeToMutate(std::vector<MutationCandidate> &candidates, PRNG* prng);

  // global vector of other trees with unique coverage
  // used by splice mutator etc.
  static std::vector<Grammar::TreeNode*> interesting_trees;
  Mutex interesting_trees_mutex;

  // Installed by linked_ids.cpp; null in loose-only builds.
  static LinkedHooks linked_hooks_;

  Grammar *grammar;
  double mutation_falloff;
};

