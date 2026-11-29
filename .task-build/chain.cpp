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
	int p=0; float amp;
public:
	PatternReader(float a):amp(a){}
	bool isSeekable() const override {return true;}
	void seek(int n) override {p=n<0?0:n;}
	int getLength() const override {return 1<<20;}
	int getPosition() const override {return p;}
	Specs getSpecs() const override {return {8000,CHANNELS_MONO};}
	void read(int& n,bool&e,sample_t*b) override {
		for(int i=0;i<n;++i){int k=p+i;b[i]=amp*((k%7)-3)/3.0f;} p+=n;e=false;}
};
class PatternSound : public ISound {
	float amp;
public:
	PatternSound(float a):amp(a){}
	std::shared_ptr<IReader> createReader() override {return std::make_shared<PatternReader>(amp);}
};
static std::vector<float> readN(std::shared_ptr<IReader> r,int f){std::vector<float>b(f*2);int n=f;bool e=false;r->read(n,e,b.data());return b;}
int main(){
	const int R=8000; const float map=.70710678f;
	// C drives B, B drives A. All begin at 0; attack/release 0 for instant response.
	Sequence s({R,CHANNELS_STEREO},25,false);
	auto A=s.add(std::make_shared<PatternSound>(0.5f),0.0,1.0,0.0);
	auto B=s.add(std::make_shared<PatternSound>(0.5f),0.0,1.0,0.0);
	auto C=s.add(std::make_shared<PatternSound>(0.9f),0.0,1.0,0.0);
	DuckingSettings d{0.3f,4.f,0.f,0.f,0};
	s.setDucking(A,B,d); // A ducked by B (pre-duck B)
	s.setDucking(B,C,d); // B ducked by C
	auto out=readN(s.createReader(),200);

	// Independent reference.
	double maxd=0;
	for(int n=0;n<200;++n){
		float aRaw=0.5f*((n%7)-3)/3.0f;
		float bRaw=0.5f*((n%7)-3)/3.0f;
		float cRaw=0.9f*((n%7)-3)/3.0f;
		auto gain=[&](float amp){ float A2=std::fabs(amp)*map; return A2<=0.3f?1.f:
			std::exp((1.f-1.f/4.f)*std::log(0.3f/A2)); };
		float gB=gain(cRaw);          // B's detector sees pre-duck C
		float bOut=bRaw*gB;
		float gA=gain(bRaw);          // A's detector sees pre-duck B, NOT bOut
		float aOut=aRaw*gA;
		float expect=(aOut+bOut+cRaw)*map;
		maxd=std::max(maxd,(double)std::fabs(out[n*2]-expect));
	}
	printf("chain maxdiff=%g\n",maxd);
	return maxd<=2e-5f?0:1;
}
