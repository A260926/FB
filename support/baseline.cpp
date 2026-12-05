#define Uses_TRect
#define Uses_TEditor
#define Uses_TMemo
#define Uses_TEvent
#include <tvision/tv.h>
#include <cassert>
#include <cstring>
#include <iostream>
#include <string>
static std::string text(TEditor &e) {
 std::string s(e.bufLen,0);
 assert(e.getText(0,TSpan<char>(&s[0],s.size()))==s.size()); return s;
}
static void load(TEditor &e,const std::string &s) {
 std::memcpy(e.buffer+e.bufSize-s.size(),s.data(),s.size());e.setBufLen(s.size());
}
int main() {
 auto *left=new TEditor(TRect(0,0,20,5),nullptr,nullptr,nullptr,512);
 auto *right=new TEditor(TRect(0,0,12,3),nullptr,nullptr,nullptr,512);
 load(*left,"abc\ndef\n");load(*right,"abc\ndef\n");
 left->setSelect(1,2,False);assert(left->insertText("XYZ",3,False));
 assert(text(*left)=="aXYZc\ndef\n");assert(left->bufLen==10);assert(left->curPtr==4);
 assert(left->curPos.x==4 && left->curPos.y==0);
 std::cout<<"NORMAL replace bytes=10 cursor=4,0 text=aXYZc/def\n";
 left->undo();assert(text(*left)=="abc\ndef\n");assert(left->bufLen==8);
 std::cout<<"NORMAL undo bytes=8 restored=abc/def\n";
 left->setSelect(4,7,True);assert(left->insertText("Q\nR",3,False));
 assert(text(*left)=="abc\nQ\nR\n");assert(left->limit.y==4);
 assert(right->buffer!=left->buffer && text(*right)=="abc\ndef\n");
 std::cout<<"NORMAL multiline bytes=8 lines=4; independent right bytes=8\n";
 auto *memo=new TMemo(TRect(0,0,8,2),nullptr,nullptr,nullptr,128);
 load(*memo,"memo");std::string out(memo->dataSize(),0);memo->getData(&out[0]);
 auto *data=reinterpret_cast<TMemoData *>(&out[0]);assert(data->length==4);assert(std::memcmp(data->buffer,"memo",4)==0);
 std::cout<<"NORMAL TMemo getData bytes=4; independent buffers=2\n";
 TObject::destroy(left);assert(text(*right)=="abc\ndef\n");TObject::destroy(right);TObject::destroy(memo);
}
