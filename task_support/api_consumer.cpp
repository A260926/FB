// Fixed consumer exercises a non-empty editable operand and an owned old snapshot.
#include <manifold/editable_csg.h>
#include <cmath>
int main(){
 using namespace manifold;EditableCSG s;
 auto h=s.Add(Manifold::Cube({1,1,1}));auto leaf=s.Leaf(h);auto old=s.Read(leaf);
 if(old.revision!=0||std::abs(old.value.Volume()-1)>1e-9)return 20;
 auto revision=s.Commit({{h,Manifold::Cube({2,2,2})}});auto now=s.Read(leaf);
 if(revision!=1||now.revision!=1||std::abs(now.value.Volume()-8)>1e-9||std::abs(old.value.Volume()-1)>1e-9)return 21;
 if(s.EvaluationCount()!=0)return 22;
 return 0;
}
