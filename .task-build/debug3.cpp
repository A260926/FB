#include "sequence/Sequence.h"
#include "sequence/SequenceEntry.h"
#include "sequence/Ducking.h"
#include "ISound.h"
#include "IReader.h"
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>
using namespace aud;
class PatternReader : public IReader {
	int p = 0; float amp;
public:
	PatternReader(float a) : amp(a) {}
	bool isSeekable() const override { return true; }
	void seek(int n) override { p = n < 0 ? 0 : n; }
	int getLength() const override { return 1 << 20; }
	int getPosition() const override { return p; }
	Specs getSpecs() const override { return {8000, CHANNELS_MONO}; }
	void read(int& n, bool& eos, sample_t* b) override {
		for (int i = 0; i < n; ++i) { int k=p+i; b[i]=amp*((k%7)-3)/3.0f; }
		p += n; eos = false;
	}
};
class PatternSound : public ISound {
	float amp;
public:
	PatternSound(float a) : amp(a) {}
	std::shared_ptr<IReader> createReader() override { return std::make_shared<PatternReader>(amp); }
};
static std::vector<float> render(Sequence& s, int from, int to) {
	auto r = s.createReader();
	std::vector<float> out(to*2); int n=to; bool e=false;
	r->read(n,e,out.data());
	return out;
}
int main(){
	const int R=8000;
	// Key only.
	Sequence sk({R,CHANNELS_STEREO},25,false);
	sk.add(std::make_shared<PatternSound>(0.8f),0.02,0.08,0.0);
	auto k=render(sk,0,800);
	// Target only.
	Sequence st({R,CHANNELS_STEREO},25,false);
	st.add(std::make_shared<PatternSound>(0.5f),0.0,1.0,0.0);
	auto t=render(st,0,200);
	// Both, no ducking.
	Sequence sb({R,CHANNELS_STEREO},25,false);
	auto tg=sb.add(std::make_shared<PatternSound>(0.5f),0.0,1.0,0.0);
	sb.add(std::make_shared<PatternSound>(0.8f),0.02,0.08,0.0);
	auto b=render(sb,0,200);
	int first=-1,last=-1;
	for(int n=0;n<800;++n) if(k[n*2]!=0.f){if(first<0)first=n;last=n;}
	printf("key nonzero range: %d..%d\n",first,last);
	for(int n=158;n<166;++n) printf("k[%d]=%.6f\n",n,k[n*2]);
	return 0;
}
