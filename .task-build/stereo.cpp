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
// Stereo deterministic source with distinct channel signs.
class StReader : public IReader {
	int p=0; float amp;
public:
	StReader(float a):amp(a){}
	bool isSeekable() const override {return true;}
	void seek(int n) override {p=n<0?0:n;}
	int getLength() const override {return 1<<20;}
	int getPosition() const override {return p;}
	Specs getSpecs() const override {return {8000,CHANNELS_STEREO};}
	void read(int& n,bool&e,sample_t*b) override {
		for(int i=0;i<n;++i){int k=p+i;
			b[i*2]  = amp*(((k%5)-2)/2.0f);       // -amp..amp
			b[i*2+1]= -b[i*2];
		} p+=n;e=false;}
};
class StSound : public ISound {
	float amp;
public:
	StSound(float a):amp(a){}
	std::shared_ptr<IReader> createReader() override {return std::make_shared<StReader>(amp);}
};
static std::vector<float> readN(std::shared_ptr<IReader> r,int f){std::vector<float>b(f*2);int n=f;bool e=false;r->read(n,e,b.data());return b;}
int main(){
	const int R=8000; int fails=0;
	Sequence s({R,CHANNELS_STEREO},25,false);
	auto t=s.add(std::make_shared<StSound>(0.5f),0.0,1.0,0.0);
	auto k=s.add(std::make_shared<StSound>(0.9f),0.02,0.08,0.0);
	// constant entry volume 0.5
	float v=0.5f; t->getAnimProperty(AP_VOLUME)->write(&v);
	s.setDucking(t,k,DuckingSettings{0.3f,4.f,0.f,0.f,4});
	auto out=readN(s.createReader(),300);

	// Reference: key post-volume(1.0) stereo, target post-volume(0.5), detector max |L|,|R|.
	double maxd=0;
	for(int n=0;n<300;++n){
		bool kin = n>=160 && n<640;
		float kL = kin? 0.9f*(((n-160)%5-2)/2.0f):0.f;
		float kR = -kL;
		float tL = 0.5f*0.5f*((n%5-2)/2.0f);
		float tR = -tL;
		float A=std::max(std::fabs(kL),std::fabs(kR));
		float g = A<=0.3f?1.f:std::exp(0.75f*std::log(0.3f/A));
		// lookahead 4: amplitude at n+4
		bool kin2 = (n+4)>=160 && (n+4)<640;
		float kL2 = kin2?0.9f*((((n+4-160)%5)-2)/2.0f):0.f;
		float A2=std::fabs(kL2);
		float g2= A2<=0.3f?1.f:std::exp(0.75f*std::log(0.3f/A2));
		maxd=std::max(maxd,(double)std::fabs(out[n*2]  - (kL + tL*g2)));
		maxd=std::max(maxd,(double)std::fabs(out[n*2+1]- (kR + tR*g2)));
		(void)g;
	}
	printf("stereo maxdiff=%g\n",maxd);
	if(maxd>2e-5f) ++fails;

	// No silence delay at start: first frames equal unducked target (key silent).
	Sequence s0({R,CHANNELS_STEREO},25,false);
	auto t0=s0.add(std::make_shared<StSound>(0.5f),0.0,1.0,0.0);
	float v0=0.5f; t0->getAnimProperty(AP_VOLUME)->write(&v0);
	auto plain=readN(s0.createReader(),160);
	double md0=0; for(int n=0;n<156;++n){md0=std::max(md0,(double)std::fabs(out[n*2]-plain[n*2]));md0=std::max(md0,(double)std::fabs(out[n*2+1]-plain[n*2+1]));}
	printf("head no-delay maxdiff=%g\n",md0);
	if(md0>2e-5f) ++fails;
	return fails;
}
