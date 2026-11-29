#pragma once
#include "mutators/grammar/grammar.h"
#include "mutators/grammar/grammarmutator.h"
#include <memory>
#include <cstring>
#include <vector>
#include <stdexcept>
class ScriptPRNG : public PRNG {
 std::vector<uint32_t> words; size_t at=0; uint32_t state=123456789;
public:
 explicit ScriptPRNG(std::vector<uint32_t> w):words(w){}
 uint32_t Rand() override {if(at<words.size())return words[at++];state^=state<<13;state^=state>>17;state^=state<<5;return state;}
};
inline std::string text(Grammar& g,Sample& s){std::unique_ptr<Grammar::TreeNode> t(g.DecodeSample(&s));if(!t)throw std::runtime_error("decode failed");std::string out;g.ToString(t.get(),out);return out;}
inline Sample make_sample(Grammar& g,std::vector<uint32_t> words){ScriptPRNG rng(words);std::unique_ptr<Grammar::TreeNode> t(g.GenerateTree("root",&rng));if(!t)throw std::runtime_error("generate failed");Sample s;g.EncodeSample(t.get(),&s);return s;}
inline std::string delivered(const Sample& s){uint64_t n=0;if(s.size<8)throw std::runtime_error("short prefix");memcpy(&n,s.bytes,8);if(n>s.size-8)throw std::runtime_error("invalid prefix");return std::string(s.bytes+8,size_t(n));}
