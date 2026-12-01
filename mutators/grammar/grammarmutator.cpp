#include "common.h"
#include "grammarmutator.h"

#define MUTATOR_REPEAT_PROB 0.5

std::vector<Grammar::TreeNode*> GrammarMutator::interesting_trees;

GrammarMutator::LinkedHooks GrammarMutator::linked_hooks_ = {};

void GrammarMutator::SetLinkedHooks(const LinkedHooks& hooks) {
	linked_hooks_ = hooks;
}

Grammar::TreeNode* GrammarMutator::GenerateTreeNoFail(Grammar::Symbol* symbol, PRNG* prng) {
	Grammar::TreeNode* tree = NULL;
	size_t i = 0;
	do {
		if ((i > 0) && (i % 100 == 0)) {
			WARN("Repeatedly failing to generate sample from grammar\n");
		}
		tree = grammar->GenerateTree(symbol, prng);
	} while (!tree);
	return tree;
}

Grammar::TreeNode* GrammarMutator::GenerateTreeNoFail(const char* symbol, PRNG* prng) {
	std::string symbol_string;
	symbol_string = symbol;
	Grammar::Symbol* s = grammar->GetSymbol(symbol_string);
	if (!s) {
		FATAL("Symbol %s not found in grammar", symbol);
	}
	return GenerateTreeNoFail(s, prng);
}

GrammarMutatorContext::GrammarMutatorContext(Sample* sample, Grammar* grammar) {
	tree = grammar->DecodeSample(sample);
	if (!tree) {
		FATAL("Error decoding grammar sample");
	}
}

bool GrammarMutator::GenerateSample(Sample* sample, PRNG* prng) {
	Grammar::TreeNode *tree = GenerateTreeNoFail("root", prng);
	grammar->EncodeSample(tree, sample);
	delete tree;
	return true;
}


double GrammarMutator::GetMutationCandidates(std::vector<MutationCandidate>& candidates, Grammar::TreeNode* node, Grammar::Symbol* filter, int depth, int maxdepth, double p, bool just_repeat, const std::vector<size_t>& path) {
	if (depth == 0) candidates.clear();
	if (depth > maxdepth) return 0;
	if (node->type == Grammar::STRINGTYPE) return 0;
	if (!filter || (node->symbol == filter)) {
		if (!just_repeat || node->symbol->repeat) {
			candidates.push_back({ node, depth, p, path });
		}
	}
	for (size_t child_index = 0; child_index < node->children.size(); child_index++) {
		Grammar::TreeNode* child = node->children[child_index];
		if (child->type == Grammar::STRINGTYPE) continue;
		std::vector<size_t> child_path = path;
		child_path.push_back(child_index);
		GetMutationCandidates(candidates, child, filter, depth + 1, maxdepth, p/mutation_falloff, just_repeat, child_path);
	}
	return p;
}

GrammarMutator::MutationCandidate* GrammarMutator::GetNodeToMutate(std::vector<MutationCandidate>& candidates, PRNG* prng) {
	if (candidates.empty()) return NULL;
	double psum = 0;
	for (int i = 0; i < candidates.size(); i++) {
		psum += candidates[i].p;
	}
	if (psum == 0) return NULL;
	double p = prng->RandReal() * psum;
	double sum = 0;
	for (int i = 0; i < candidates.size(); i++) {
		sum += candidates[i].p;
		if ((p < sum) || (i == (candidates.size() - 1))) {
			return &candidates[i];
			break;
		}
	}
	return NULL;
}

MutatorSampleContext* GrammarMutator::CreateSampleContext(Sample* sample) {
	GrammarMutatorContext *context = new GrammarMutatorContext(sample, grammar);
	// we are abusing the fact that CreateSampleContext is only called
	// for interesting samples
	interesting_trees_mutex.Lock();
	interesting_trees.push_back(context->tree);
	interesting_trees_mutex.Unlock();
	return context;
}

void GrammarMutator::InitRound(Sample* input_sample, MutatorSampleContext* context) {
	current_sample = ((GrammarMutatorContext *)context)->tree;
}

bool GrammarMutator::Mutate(Sample* inout_sample, PRNG* prng, std::vector<Sample*>& all_samples) {
	Grammar::TreeNode new_sample;

	int mutator_success = 0;
	// in a small number of cases mutator will attempt to generate samples
	double rand_mutator_select = prng->RandReal();
	if (rand_mutator_select < 0.1) {
		Grammar::TreeNode* generated = grammar->GenerateTree("root", prng);
		if (generated) {
			new_sample.Replace(generated);
			mutator_success = 1;
		}
	}

	if (mutator_success) {
		grammar->EncodeSample(&new_sample, inout_sample);
		return true;
	}

	new_sample = *current_sample;

	// otherwise, randomly selects a specific mutator
	// and potentially repeats the process with the same sample
	for (int i = 0; i < 100; i++) {
		mutator_success = 0;

		GetMutationCandidates(candidates, &new_sample, NULL, 0, MAX_DEPTH, 1);
		GetMutationCandidates(repeat_candidates, &new_sample, NULL, 0, MAX_DEPTH, 1, true);

		double rand_mutator_select = prng->RandReal();
		if (rand_mutator_select < 0.3) {
			if (ReplaceNode(&new_sample, prng)) {
				mutator_success++;
			}
		} else if (rand_mutator_select < 0.5) {
			if (Splice(&new_sample, prng)) {
				mutator_success++;
			}
		} else if (rand_mutator_select < 0.8) {
			if (RepeatMutator(&new_sample, prng)) {
				mutator_success++;
			}
		} else {
			if (RepeatSplice(&new_sample, prng)) {
				mutator_success++;
			}
		}

		if (mutator_success) {
			// flip a coin and potentially do another round of mutation
			if (prng->RandReal() > MUTATOR_REPEAT_PROB) break;
		}
	}

	if (!mutator_success) {
		WARN("Repeatedly failing to mutate a sample. Check grammar.");
	}

	grammar->EncodeSample(&new_sample, inout_sample);

	return true;
}

int GrammarMutator::ReplaceNode(Grammar::TreeNode* tree, PRNG* prng) {
	MutationCandidate* mutation_candidate = GetNodeToMutate(candidates, prng);
	if (!mutation_candidate) {
		FATAL("Error selecting grammar node to mutate");
	}

	Grammar::TreeNode* node_to_mutate = mutation_candidate->node;
	// printf("Mutating node %s\n", node_to_mutate->symbol->name.c_str());
	Grammar::TreeNode* replacement = grammar->GenerateTree(node_to_mutate->symbol, prng, mutation_candidate->depth);
	if (replacement) {
		node_to_mutate->Replace(replacement);
		if (grammar->LinkedIDsEnabled() && linked_hooks_.propagate_edit) {
			// Propagate this exact replacement to every ID-corresponding peer
			// in the same rule-instance closure (including nested groups).
			std::string linked_error;
			if (!linked_hooks_.propagate_edit(*grammar, tree, mutation_candidate->path, &linked_error)) {
				WARN("Linked ID propagation after Replace failed: %s", linked_error.c_str());
			}
		}
		return 1;
	} else {
		return 0;
	}
}

int GrammarMutator::Splice(Grammar::TreeNode* tree, PRNG* prng) {
	MutationCandidate* current_candidate = GetNodeToMutate(candidates, prng);
	if (!current_candidate) return 0;
	Grammar::TreeNode* node = current_candidate->node;

	Grammar::TreeNode* other_tree = NULL;
	size_t num_others = 0;

	interesting_trees_mutex.Lock();
	num_others = interesting_trees.size();
	if (!num_others) {
		interesting_trees_mutex.Unlock();
		return 0;
	}
	other_tree = interesting_trees[prng->Rand() % num_others];
	interesting_trees_mutex.Unlock();

	GetMutationCandidates(splice_candidates, other_tree, node->symbol, 0, current_candidate->depth, 1);
	if (splice_candidates.empty()) return 0;

	MutationCandidate* other_candidate = GetNodeToMutate(splice_candidates, prng);
	if (!other_candidate) return 0;

	// actually do the splice
	if (grammar->LinkedIDsEnabled() && linked_hooks_.splice_tree) {
		// Random Splice reuses the same linked edit machinery as
		// LinkedSplice: symbol identity check, closure propagation and
		// independent deep copies for every affected peer.
		std::string linked_error;
		if (!linked_hooks_.splice_tree(*grammar, tree, current_candidate->path,
		                               other_tree, other_candidate->path,
		                               &linked_error)) {
			WARN("Linked Splice failed: %s", linked_error.c_str());
			return 0;
		}
		return 1;
	}
	*node = *other_candidate->node;

	return 1;
}

int GrammarMutator::RepeatMutator(Grammar::TreeNode* tree, PRNG* prng) {
	if (repeat_candidates.empty()) return 0;
	MutationCandidate *candidate = GetNodeToMutate(repeat_candidates, prng);
	if (!candidate) return 0;
	Grammar::TreeNode *node = candidate->node;

	int mutate_position = 0;
	if(!node->children.empty()) mutate_position = prng->Rand() % node->children.size();

	auto iter = node->children.begin();
	int position = 0;
	for (; position < mutate_position; position++) iter++;

	int do_delete = 0;
	int do_insert = 0;
	double rand_mutator_select = prng->RandReal();

	if (rand_mutator_select < 0.2) {
		do_delete = 1;
	} else if (rand_mutator_select < 0.4) {
		do_delete = 1;
		do_insert = 1;
	} else {
		do_insert = 1;
	}

	int ret = 0;

	// do generation here so we can return early if it failed
	std::vector<Grammar::TreeNode*> new_children;
	if (do_insert) {
		while (1) {
			Grammar::TreeNode* child = grammar->GenerateTree(node->symbol->repeat_symbol, prng, candidate->depth + 1);
			if (child) new_children.push_back(child);
			if (prng->RandReal() > REPEAT_PROBABILITY) break;
		}
		if (new_children.empty()) return 0;
	}

	if (do_delete) {
		while (1) {
			if (iter == node->children.end()) break;
			delete *iter;
			iter = node->children.erase(iter);
			if (prng->RandReal() > REPEAT_PROBABILITY) break;
		}
	}

	if (do_insert) {
		if (iter != node->children.end()) iter++;
		for (auto iter2 = new_children.begin(); iter2 != new_children.end(); iter2++) {
			Grammar::TreeNode* child = *iter2;
			iter = node->children.insert(iter, child);
			iter++;
		}
	}

	if (grammar->LinkedIDsEnabled() && linked_hooks_.propagate_edit) {
		// The repeat node may itself be one copy of an outer ID group; mirror
		// the resulting ordered child list (rule ownership and inner scopes
		// included) to every closure peer. Repeat children stay independently
		// owned and ordered inside each copy.
		std::string linked_error;
		if (!linked_hooks_.propagate_edit(*grammar, tree, candidate->path, &linked_error)) {
			WARN("Linked repeat propagation failed: %s", linked_error.c_str());
		}
	}

	return 1;
}

int GrammarMutator::RepeatSplice(Grammar::TreeNode* tree, PRNG* prng) {
	if (repeat_candidates.empty()) return 0;
	MutationCandidate* candidate = GetNodeToMutate(repeat_candidates, prng);
	if (!candidate) return 0;
	Grammar::TreeNode* node = candidate->node;

	// TODO: put this in a function
	Grammar::TreeNode* other_tree = NULL;
	size_t num_others = 0;

	interesting_trees_mutex.Lock();
	num_others = interesting_trees.size();
	if (!num_others) {
		interesting_trees_mutex.Unlock();
		return 0;
	}
	other_tree = interesting_trees[prng->Rand() % num_others];
	interesting_trees_mutex.Unlock();

	GetMutationCandidates(splice_candidates, other_tree, node->symbol, 0, candidate->depth, 1, true);
	if (splice_candidates.empty()) return 0;

	MutationCandidate* other_candidate = GetNodeToMutate(splice_candidates, prng);
	if (!other_candidate) return 0;

	Grammar::TreeNode* other_node = other_candidate->node;

	int mutate_position = 0;
	if(!node->children.empty()) mutate_position = prng->Rand() % node->children.size();
	
	int other_position = 0;
	if (!other_node->children.empty()) other_position = prng->Rand() % other_node->children.size();

	auto iter = node->children.begin();
	for (int i=0; i < mutate_position; i++) iter++;

	auto other_iter = other_node->children.begin();
	for (int i = 0; i < other_position; i++) other_iter++;

	int do_delete = 0;
	double rand_mutator_select = prng->RandReal();
	if (rand_mutator_select < 0.4) {
		do_delete = 1;
	}

	if (do_delete) {
		while (1) {
			if (iter == node->children.end()) break;
			delete* iter;
			iter = node->children.erase(iter);
			if (prng->RandReal() > REPEAT_PROBABILITY) break;
		}
	}

	if (iter != node->children.end()) iter++;
	while (1) {
		if (other_iter == other_node->children.end()) break;
		Grammar::TreeNode* child = new Grammar::TreeNode(**other_iter);
		iter = node->children.insert(iter, child);
		iter++;
		other_iter++;
		if (prng->RandReal() > REPEAT_PROBABILITY) break;
	}

	if (grammar->LinkedIDsEnabled() && linked_hooks_.propagate_edit) {
		// Mirror the mixed repeat child list through the same ID closure so
		// outer linked repeat peers receive the identical edit; the donor
		// tree is only read and deep-copied.
		std::string linked_error;
		if (!linked_hooks_.propagate_edit(*grammar, tree, candidate->path, &linked_error)) {
			WARN("Linked repeat-splice propagation failed: %s", linked_error.c_str());
		}
	}

	return 1;
}
