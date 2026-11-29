#include "task_support/fixture.h"
#include <iostream>
class Probe : public GrammarMutator {
public:
 using GrammarMutator::GrammarMutator;
 int replace_second(Grammar::TreeNode* root, PRNG* rng){candidates.clear();candidates.push_back({root->children.at(2),1,1});return ReplaceNode(root,rng);}
};
int main(){
 Grammar g;if(!g.Read("fixtures/linked.grammar"))return 1;
 Sample s=make_sample(g,{0,0});if(text(g,s)!="a|a" || delivered(s)!="a|a")return 2;
 std::unique_ptr<Grammar::TreeNode> tree(g.DecodeSample(&s));Probe m(&g,1.0);ScriptPRNG change({0,1});
 if(!m.replace_second(tree.get(),&change))return 3;
 Sample changed;g.EncodeSample(tree.get(),&changed);
 if(text(g,changed)!="a|b" || delivered(changed)!="a|b" || text(g,s)!="a|a")return 4;
 std::cout<<"BASELINE_GRAMMAR generated=a|a encoded_roundtrip=ok\n";
 std::cout<<"BASELINE_MUTATION second_copy=a|b original=a|a linkage=not_preserved\n";
 return 0;
}
