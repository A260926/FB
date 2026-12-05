#define Uses_TEditor
#define Uses_TRect
#include <tvision/tv.h>
#include <string>
#include <cstdlib>
static std::string contents(TEditor &e) {
 std::string s(e.bufLen,0);if(e.getText(0,TSpan<char>(&s[0],s.size()))!=s.size())std::abort();return s;
}
void task_production_smoke() {
 auto *a=new TEditor(TRect(0,0,12,3),nullptr,nullptr,nullptr,128);
 auto *b=new TEditor(TRect(0,0,10,2),nullptr,nullptr,nullptr,128);
 b->shareDocument(*a);
 if(!a->insertText("left",4,False) || contents(*b)!="left")std::abort();
 b->setSelect(4,4,False);
 if(!b->insertText("!",1,False) || contents(*a)!="left!")std::abort();
 a->undo();
 if(contents(*a)!="left" || contents(*b)!="left")std::abort();
 TObject::destroy(a);
 if(contents(*b)!="left" || !b->insertText("x",1,False))std::abort();
 TObject::destroy(b);
}
