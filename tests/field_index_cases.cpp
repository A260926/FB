// OpenDML AVI_INDEX_2FIELD test cases.
//
// All inputs are built locally in C++; the "payloads" are fixed, undecoded
// byte patterns (no JPEG parsing, no media tools, no third-party code).

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>

#include "task_support/check.h"
#include "avilib.h"
#include "avidef.h"

using namespace std;

namespace {

// --------------------------------------------------------------------------
// small byte-buffer / little-endian helpers
// --------------------------------------------------------------------------
struct Buf {
	vector<uint8_t> b;
	void u8(uint8_t v){ b.push_back(v); }
	void u16(uint16_t v){ b.push_back((uint8_t)v); b.push_back((uint8_t)(v>>8)); }
	void u32(uint32_t v){ for(int i=0;i<4;i++) b.push_back((uint8_t)(v>>(8*i))); }
	void u64(uint64_t v){ for(int i=0;i<8;i++) b.push_back((uint8_t)(v>>(8*i))); }
	void fcc(const char *s){ for(int i=0;i<4;i++) b.push_back((uint8_t)s[i]); }
	void raw(const void *p, size_t n){ const uint8_t *q=(const uint8_t *)p; b.insert(b.end(), q, q+n); }
	void padEven(){ if(b.size()&1u) b.push_back(0); }
};

uint32_t rd32(const vector<uint8_t> &f, size_t p){
	uint32_t v=0; for(int i=0;i<4;i++) v |= (uint32_t)f[p+i] << (8*i); return v;
}
uint16_t rd16(const vector<uint8_t> &f, size_t p){
	return (uint16_t)(f[p] | ((uint16_t)f[p+1]<<8));
}
uint64_t rd64(const vector<uint8_t> &f, size_t p){
	uint64_t v=0; for(int i=0;i<8;i++) v |= (uint64_t)f[p+i] << (8*i); return v;
}
bool isFcc(const vector<uint8_t> &f, size_t p, const char *s){
	for(int i=0;i<4;i++) if(f[p+i] != (uint8_t)s[i]) return false; return true;
}

void chunk(Buf &out, const char *id, const vector<uint8_t> &data){
	out.fcc(id); out.u32((uint32_t)data.size()); out.raw(data.data(), data.size()); out.padEven();
}
// returns the absolute position of the LIST size field (for listPatch)
size_t listBegin(Buf &out, const char *type){
	size_t tagPos = out.b.size();
	out.fcc("LIST"); out.u32(0); out.fcc(type);
	return tagPos + 4;
}
uint32_t listPatch(Buf &out, size_t listSizePos){
	uint32_t sz = (uint32_t)out.b.size() - (uint32_t)listSizePos - 4u;
	for(int i=0;i<4;i++) out.b[listSizePos+i] = (uint8_t)(sz>>(8*i));
	return sz;
}

string tmpPath(const char *name){
	const char *d = getenv("TMPDIR");
	string base = (d && *d) ? string(d) : string("/tmp");
	if(!base.empty() && base[base.size()-1] != '/') base.push_back('/');
	return base + string("avilib_field_") + name + ".avi";
}

bool readFile(const string &path, vector<uint8_t> &out){
	FILE *fp = fopen(path.c_str(), "rb");
	if(!fp) return false;
	fseek(fp, 0, SEEK_END);
	long n = ftell(fp);
	fseek(fp, 0, SEEK_SET);
	out.resize((size_t)n);
	bool ok = fread(out.data(), 1, (size_t)n, fp) == (size_t)n;
	fclose(fp);
	return ok;
}
bool writeFile(const string &path, const vector<uint8_t> &in){
	FILE *fp = fopen(path.c_str(), "wb");
	if(!fp) return false;
	bool ok = fwrite(in.data(), 1, in.size(), fp) == in.size();
	fclose(fp);
	return ok;
}
void put32(vector<uint8_t> &f, size_t p, uint32_t v){
	for(int i=0;i<4;i++) f[p+i]=(uint8_t)(v>>(8*i));
}
void put16(vector<uint8_t> &f, size_t p, uint16_t v){
	f[p]=(uint8_t)v; f[p+1]=(uint8_t)(v>>8);
}

// recursive RIFF walk: records every ordinary chunk's id/position/size
struct ChunkInfo {
	char id[5];
	uint64_t start;     // position of the fourcc
	uint64_t dataStart; // first payload byte
	uint32_t size;      // declared cb
};
void walk(const vector<uint8_t> &f, uint64_t start, uint64_t end, vector<ChunkInfo> &out){
	uint64_t p = start;
	while(p + 8 <= end){
		ChunkInfo ci;
		for(int i=0;i<4;i++) ci.id[i] = (char)f[p+i];
		ci.id[4]=0;
		uint32_t sz = rd32(f, p+4);
		ci.start = p; ci.dataStart = p+8; ci.size = sz;
		uint64_t next = p + 8 + (sz & ~(uint64_t)1);
		if(next > end) break;
		if(!memcmp(ci.id,"RIFF",4) || !memcmp(ci.id,"LIST",4)){
			// skip the form/list type, descend into the children
			walk(f, p+12, next, out);
		} else {
			out.push_back(ci);
		}
		p = next;
	}
}
const ChunkInfo *findChunk(const vector<ChunkInfo> &chunks, const char *id, size_t from=0){
	for(size_t i=from;i<chunks.size();i++)
		if(!memcmp(chunks[i].id,id,4)) return &chunks[i];
	return 0;
}

// top-level RIFF/AVIX sections: returns each section's on-disk extent
struct RiffSection { uint64_t start; uint32_t declared; uint64_t extent; };
vector<RiffSection> findRiffSections(const vector<uint8_t> &f){
	vector<RiffSection> out;
	for(size_t p=0;p+12<=f.size();){
		if(isFcc(f,p,"RIFF")){
			uint32_t sz = rd32(f,p+4);
			RiffSection s; s.start=p; s.declared=sz; s.extent=8ull+sz;
			out.push_back(s);
			p = (size_t)(p + 8ull + sz);
		} else p++;
	}
	return out;
}

// --------------------------------------------------------------------------
// deterministic field payloads
// --------------------------------------------------------------------------
vector<uint8_t> makeField(uint32_t frame, uint32_t which, uint32_t len){
	vector<uint8_t> v(len);
	uint8_t base = which == 0 ? 0xA0 : 0xC0;
	for(uint32_t k=0;k<len;k++)
		v[k] = (uint8_t)(base + (frame*13u + k*7u + which) % 0x30u);
	return v;
}

// (len0,len1) pairs covering unequal fields, odd first field, odd whole frame
const uint32_t g_pairLens[][2] = {
	{7,5},   // odd first field, even total
	{8,5},   // odd total
	{11,7},  // odd first field, even total
	{6,9},   // odd total
	{13,10}, // odd total
	{4,4},   // equal, even
	{9,3},   // odd first, even total
	{10,7},  // odd total
};
const uint32_t g_pairCount = sizeof(g_pairLens)/sizeof(g_pairLens[0]);

// --------------------------------------------------------------------------
// hand-built, fully independent 2-field AVI (one video stream, no audio)
struct HandFrame { vector<uint8_t> f0, f1; uint64_t payOff, fieldOff; uint32_t total; bool key; };

vector<uint8_t> buildHandAvi(const string &path, const vector<HandFrame> &frames,
                             uint64_t baseOverride, bool corruptCut, uint32_t badEntryIndex){
	Buf root;
	size_t superEntryPos = 0;
	root.fcc("RIFF"); size_t riffSizePos = root.b.size(); root.u32(0); root.fcc("AVI ");

	// hdrl
	size_t hdrlPos = listBegin(root, "hdrl");
	{
		Buf avih;
		for(int i=0;i<56;i++) avih.u8(0); // exactly the AVIMAINHEADER payload
		// dwMicroSecPerFrame@0 = 1,000,000 ; dwTotalFrames@16 ; dwStreams@24
		avih.b[0]=0x40;avih.b[1]=0x42;avih.b[2]=0x0f;
		avih.b[16]=(uint8_t)frames.size();
		avih.b[24]=1;
		chunk(root, "avih", avih.b);

		size_t strlPos = listBegin(root, "strl");
		{
			// full AVISTREAMHEADER image (64 bytes): fcc, cb, fccType, ...,
			// dwScale@28, dwRate@32 -- matching how the library lays strh out
			Buf strh; for(int i=0;i<64;i++) strh.u8(0);
			strh.b[0]='s';strh.b[1]='t';strh.b[2]='r';strh.b[3]='h';
			strh.b[4]=60; // cb = payload after fcc/cb
			strh.b[8]='v';strh.b[9]='i';strh.b[10]='d';strh.b[11]='s'; // fccType 'vids'
			strh.b[28]=1;  // dwScale
			strh.b[32]=25; // dwRate
			chunk(root, "strh", strh.b);

			Buf strf; for(int i=0;i<40;i++) strf.u8(0);
			strf.b[0]=40; // biSize
			strf.b[4]=4; strf.b[8]=4;
			chunk(root, "strf", strf.b);

			// super index, AVI_INDEX_2FIELD
			Buf indx;
			indx.u16(4);                 // wLongsPerEntry
			indx.u8(AVI_INDEX_2FIELD);   // bIndexSubType
			indx.u8(AVI_INDEX_OF_INDEXES);
			indx.u32(1);                 // nEntriesInUse
			indx.fcc("00dc");            // dwChunkId
			indx.u32(0);indx.u32(0);indx.u32(0); // reserved
			// one super entry, qwOffset patched once the ix position is known
			indx.u64(0); // qwOffset (patch)
			indx.u32(0); // dwSize (patch)
			indx.u32((uint32_t)frames.size()); // dwDuration: frames, not fields
			size_t indxChunkPos = root.b.size();
			chunk(root, "indx", indx.b);
			// super entry sits right after the 24-byte super-index header payload
			superEntryPos = indxChunkPos + 8 + 24;
		}
		listPatch(root, strlPos);
	}
	listPatch(root, hdrlPos);

	// movi with the frame chunks; remember payload offsets
	size_t moviPos = listBegin(root, "movi");
	vector<HandFrame> &mut = const_cast<vector<HandFrame> &>(frames);
	for(size_t i=0;i<frames.size();i++){
		mut[i].payOff = root.b.size() + 8;
		mut[i].total = (uint32_t)(frames[i].f0.size() + frames[i].f1.size());
		mut[i].fieldOff = mut[i].payOff + frames[i].f0.size();
		root.fcc("00dc"); root.u32(mut[i].total);
		root.raw(frames[i].f0.data(), frames[i].f0.size());
		root.raw(frames[i].f1.data(), frames[i].f1.size());
		root.padEven();
	}
	listPatch(root, moviPos);

	// standard 2-field index
	uint64_t ixPos = root.b.size();
	Buf ix;
	ix.u16(3);                       // wLongsPerEntry
	ix.u8(AVI_INDEX_SUB_2FIELD);     // bIndexSubType
	ix.u8(AVI_INDEX_OF_CHUNKS);      // bIndexType
	ix.u32((uint32_t)frames.size()); // nEntriesInUse
	ix.fcc("00dc");
	ix.u64(baseOverride);            // qwBaseOffset
	ix.u32(0);                       // reserved
	for(size_t i=0;i<frames.size();i++){
		uint32_t frameRel = (uint32_t)(frames[i].payOff - baseOverride);
		uint32_t fieldRel = (uint32_t)(frames[i].fieldOff - baseOverride);
		if(corruptCut && i == badEntryIndex)
			fieldRel = frameRel + frames[i].total + 5; // cut beyond the frame
		uint32_t sizeField = frames[i].total;
		if(!frames[i].key) sizeField |= 0x80000000u;
		ix.u32(frameRel);
		ix.u32(sizeField);
		ix.u32(fieldRel);
	}
	chunk(root, "ix00", ix.b);

	// patch RIFF size
	uint32_t riffSize = (uint32_t)root.b.size() - 8u;
	for(int i=0;i<4;i++) root.b[riffSizePos+i] = (uint8_t)(riffSize>>(8*i));

	// patch the super index entry at the position recorded while building hdrl
	{
		size_t se = superEntryPos;
		uint64_t qw = ixPos; uint32_t ixcb = 8u + (uint32_t)ix.b.size();
		for(int i=0;i<8;i++) root.b[se+i]   = (uint8_t)(qw>>(8*i));
		for(int i=0;i<4;i++) root.b[se+8+i] = (uint8_t)(ixcb>>(8*i));
	}

	FILE *fp = fopen(path.c_str(), "wb");
	if(fp == 0) return vector<uint8_t>();
	bool ok = fwrite(root.b.data(), 1, root.b.size(), fp) == root.b.size();
	fclose(fp);
	if(!ok) return vector<uint8_t>();
	return root.b;
}

} // namespace

// ==========================================================================
// fields group: producer -> reader round trips
// ==========================================================================
static int fields_roundtrip(){
	const string path = tmpPath("fields_rt");
	aviwriter_t *w = aviwriter_create();
	TASK_CHECK(aviwriter_openDML(w,1)==1);
	TASK_CHECK(aviwriter_set_field_mode(w,0,1)==1);
	TASK_CHECK(aviwriter_set_video_props(w,0,4,4,(uint32_t)'GPMJ',64,25.0)==1);
	TASK_CHECK(aviwriter_set_frame_count(w,0,(uint32_t)g_pairCount)==1);
	TASK_CHECK(aviwriter_open(w,path.c_str())==1);

	vector<vector<uint8_t> > f0(g_pairCount), f1(g_pairCount);
	for(uint32_t i=0;i<g_pairCount;i++){
		f0[i]=makeField(i,0,g_pairLens[i][0]);
		f1[i]=makeField(i,1,g_pairLens[i][1]);
		int key = (i % 3 == 0) ? 1 : 0;
		TASK_CHECK(aviwriter_write_fields(w,0,f0[i].data(),(uint32_t)f0[i].size(),
		                                  f1[i].data(),(uint32_t)f1[i].size(),key)==1);
	}
	TASK_CHECK(aviwriter_close(w)==1);
	aviwriter_destroy(w);

	avireader_t *r = avireader_create();
	TASK_CHECK(avireader_open(r,path.c_str())==1);
	int32_t isField = 0;
	TASK_CHECK(avireader_is_field_stream(r,0,&isField)==1 && isField==1);
	uint32_t count = 0;
	TASK_CHECK(avireader_get_frame_count(r,0,&count)==1 && count==g_pairCount);

	vector<uint8_t> out(256);
	for(uint32_t i=0;i<g_pairCount;i++){
		uint32_t l0=g_pairLens[i][0], l1=g_pairLens[i][1];
		// whole frame returns the concatenated fields through the legacy entry
		memset(out.data(),0xEE,out.size());
		int32_t n = avireader_read_frame(r,i,0,out.data());
		TASK_CHECK(n == (int32_t)(l0+l1));
		TASK_CHECK(memcmp(out.data(),f0[i].data(),l0)==0);
		TASK_CHECK(memcmp(out.data()+l0,f1[i].data(),l1)==0);

		// each field individually
		memset(out.data(),0xEE,out.size());
		int32_t a = avireader_read_field(r,i,0,0,out.data(),(uint32_t)out.size());
		TASK_CHECK(a==(int32_t)l0 && memcmp(out.data(),f0[i].data(),l0)==0);
		memset(out.data(),0xEE,out.size());
		int32_t b = avireader_read_field(r,i,0,1,out.data(),(uint32_t)out.size());
		TASK_CHECK(b==(int32_t)l1 && memcmp(out.data(),f1[i].data(),l1)==0);

		// exact capacity works
		memset(out.data(),0xEE,out.size());
		TASK_CHECK(avireader_read_field(r,i,0,0,out.data(),l0)==(int32_t)l0);

		// capacity shortage reports required size as a negative magnitude and
		// must not touch the output buffer
		memset(out.data(),0xEE,out.size());
		int32_t short1 = avireader_read_field(r,i,0,1,out.data(),l1-1);
		TASK_CHECK(short1 == -(int32_t)l1);
		TASK_CHECK(out[0]==0xEE && out[l1]==0xEE);
		int32_t short0 = avireader_read_field(r,i,0,0,out.data(),0);
		TASK_CHECK(short0 == -(int32_t)l0);
		TASK_CHECK(out[0]==0xEE);

		// field index is only 0 or 1
		TASK_CHECK(avireader_read_field(r,i,0,2,out.data(),(uint32_t)out.size())==AVILIB_ERR_ARG);
	}
	// out of range frame
	TASK_CHECK(avireader_read_field(r,g_pairCount,0,0,out.data(),(uint32_t)out.size())==AVILIB_ERR_ARG);
	TASK_CHECK(avireader_close(r)==1);
	avireader_destroy(r);
	return 0;
}

static int fields_interleaved_audio(){
	const string path = tmpPath("fields_audio");
	const uint32_t N = 12;
	aviwriter_t *w = aviwriter_create();
	aviwriter_openDML(w,1);
	aviwriter_set_field_mode(w,0,1);
	TASK_CHECK(aviwriter_set_video_props(w,0,4,4,(uint32_t)'GPMJ',64,25.0)==1);
	TASK_CHECK(aviwriter_set_audio_props(w,1,1,1,8000,16000,16,2)==1);
	TASK_CHECK(aviwriter_open(w,path.c_str())==1);

	const uint8_t pcm[6] = {1,23,4,56,9,77};
	vector<vector<uint8_t> > f0(N), f1(N);
	for(uint32_t i=0;i<N;i++){
		f0[i]=makeField(i,0,5+(i%3));   // 5..7
		f1[i]=makeField(i,1,4+(i%2));   // 4..5
		TASK_CHECK(aviwriter_write_fields(w,0,f0[i].data(),(uint32_t)f0[i].size(),
		                                  f1[i].data(),(uint32_t)f1[i].size(),1)==1);
		TASK_CHECK(aviwriter_write_chunk(w,1,(void*)pcm,sizeof(pcm))==1);
	}
	TASK_CHECK(aviwriter_close(w)==1);
	aviwriter_destroy(w);

	avireader_t *r = avireader_create();
	TASK_CHECK(avireader_open(r,path.c_str())==1);
	uint32_t vframes=0, achunks=0;
	TASK_CHECK(avireader_get_frame_count(r,0,&vframes)==1 && vframes==N); // not 2N
	TASK_CHECK(avireader_get_frame_count(r,1,&achunks)==1 && achunks==N);
	avilib_streamtype_t t = avilib_UnknownStreamtype;
	TASK_CHECK(avireader_get_stream_type(r,1,&t)==1 && t==avilib_Audio);

	vector<uint8_t> out(256);
	for(uint32_t i=0;i<N;i++){
		TASK_CHECK(avireader_read_field(r,i,0,0,out.data(),(uint32_t)out.size())==(int32_t)f0[i].size());
		TASK_CHECK(memcmp(out.data(),f0[i].data(),f0[i].size())==0);
		TASK_CHECK(avireader_read_field(r,i,0,1,out.data(),(uint32_t)out.size())==(int32_t)f1[i].size());
		TASK_CHECK(memcmp(out.data(),f1[i].data(),f1[i].size())==0);
		// audio chunk untouched by video field logic
		memset(out.data(),0xEE,out.size());
		TASK_CHECK(avireader_read_frame(r,i,1,out.data())==(int32_t)sizeof(pcm));
		TASK_CHECK(memcmp(out.data(),pcm,sizeof(pcm))==0);
	}
	avireader_destroy(r);

	// raw headers: one stream tick per field pair. avih keeps the video frame
	// count only (audio chunks must never be mixed into it); the count is N,
	// not 2N fields.
	vector<uint8_t> raw; TASK_CHECK(readFile(path,raw));
	vector<ChunkInfo> ch; walk(raw,0,raw.size(),ch);
	const ChunkInfo *avih = findChunk(ch,"avih");
	const ChunkInfo *dmlh = findChunk(ch,"dmlh");
	TASK_CHECK(avih != 0 && dmlh != 0);
	TASK_CHECK(rd32(raw,avih->dataStart+16)==N); // avih video frames, not 2N, no audio
	// dmlh totals every chunk (N video + N audio); the field count is not doubled
	TASK_CHECK(rd32(raw,dmlh->dataStart)==2*N);
	return 0;
}

// ==========================================================================
// layout group: independently parse the RIFF and the two index layers
// ==========================================================================
static int layout_generated_index(){
	const string path = tmpPath("layout_idx");
	aviwriter_t *w = aviwriter_create();
	aviwriter_openDML(w,1);
	aviwriter_set_field_mode(w,0,1);
	TASK_CHECK(aviwriter_set_video_props(w,0,4,4,(uint32_t)'GPMJ',64,25.0)==1);
	TASK_CHECK(aviwriter_set_frame_count(w,0,(uint32_t)g_pairCount)==1);
	TASK_CHECK(aviwriter_open(w,path.c_str())==1);
	vector<vector<uint8_t> > f0(g_pairCount), f1(g_pairCount);
	for(uint32_t i=0;i<g_pairCount;i++){
		f0[i]=makeField(i,0,g_pairLens[i][0]);
		f1[i]=makeField(i,1,g_pairLens[i][1]);
		TASK_CHECK(aviwriter_write_fields(w,0,f0[i].data(),(uint32_t)f0[i].size(),
		                                  f1[i].data(),(uint32_t)f1[i].size(),(i%3==0))==1);
	}
	TASK_CHECK(aviwriter_close(w)==1);
	aviwriter_destroy(w);

	vector<uint8_t> f; TASK_CHECK(readFile(path,f));
	vector<ChunkInfo> chunks; walk(f,0,f.size(),chunks);

	const ChunkInfo *avih = findChunk(chunks,"avih");
	const ChunkInfo *dmlh = findChunk(chunks,"dmlh");
	const ChunkInfo *indx = findChunk(chunks,"indx");
	TASK_CHECK(avih && dmlh && indx);
	// avih keeps the first-section video frame count (no audio here)
	TASK_CHECK(rd32(f,avih->dataStart+16)==g_pairCount);
	// dmlh total frames counts frames, not fields
	TASK_CHECK(rd32(f,dmlh->dataStart)==g_pairCount);

	// super index header
	size_t sp = indx->dataStart;
	TASK_CHECK(rd16(f,sp+0)==4);                          // wLongsPerEntry
	TASK_CHECK(f[sp+2]==AVI_INDEX_2FIELD);                // bIndexSubType
	TASK_CHECK(f[sp+3]==AVI_INDEX_OF_INDEXES);            // bIndexType
	uint32_t nSuper = rd32(f,sp+4);
	TASK_CHECK(nSuper>=1);
	TASK_CHECK(isFcc(f,sp+8,"00dc"));

	// walk every standard index block referenced by the super index
	uint32_t seenFrames = 0, groupDuration = 0;
	for(uint32_t s=0;s<nSuper;s++){
		size_t ep = sp + 24 + s*16;
		uint64_t qwOff = rd64(f,ep);
		uint32_t dwSize = rd32(f,ep+8);
		uint32_t duration = rd32(f,ep+12);
		TASK_CHECK(qwOff+8 <= f.size());
		TASK_CHECK(isFcc(f,(size_t)qwOff,"ix00"));        // points at a real index block
		uint32_t cb = rd32(f,(size_t)qwOff+4);
		TASK_CHECK(cb+8==dwSize);
		size_t hp = (size_t)qwOff+8;
		TASK_CHECK(rd16(f,hp+0)==3);                      // 3-DWORD field entries
		TASK_CHECK(f[hp+2]==AVI_INDEX_SUB_2FIELD);
		TASK_CHECK(f[hp+3]==AVI_INDEX_OF_CHUNKS);
		uint32_t nEnt = rd32(f,hp+4);
		TASK_CHECK(isFcc(f,hp+8,"00dc"));
		uint64_t base = rd64(f,hp+12);
		TASK_CHECK(nEnt==duration);                       // one tick per frame
		groupDuration += duration;
		size_t pp = hp+24;
		for(uint32_t j=0;j<nEnt;j++){
			uint32_t frameRel = rd32(f,pp);
			uint32_t rawSize  = rd32(f,pp+4);
			uint32_t fieldRel = rd32(f,pp+8);
			pp += 12;
			uint32_t frameSize = rawSize & 0x7FFFFFFFu;
			uint64_t frameAbs = base + frameRel;
			uint64_t fieldAbs = base + fieldRel;
			TASK_CHECK(frameAbs+frameSize <= f.size());
			TASK_CHECK(fieldAbs>frameAbs && fieldAbs<frameAbs+frameSize);
			uint32_t fi = seenFrames++;
			TASK_CHECK(fi<g_pairCount);
			uint32_t l0=(uint32_t)f0[fi].size(), l1=(uint32_t)f1[fi].size();
			TASK_CHECK(frameSize==l0+l1);
			// index lands exactly on the field payload bytes
			TASK_CHECK(memcmp(&f[(size_t)frameAbs],f0[fi].data(),l0)==0);
			TASK_CHECK(memcmp(&f[(size_t)fieldAbs],f1[fi].data(),l1)==0);
			// no padding between the fields: field 1 starts one byte after field 0
			TASK_CHECK(fieldAbs==frameAbs+l0);
			// non-keyframe bit preserved in the top bit, never in the length
			bool expectKey = (fi%3==0);
			TASK_CHECK(((rawSize & 0x80000000u)==0)==expectKey);
		}
	}
	TASK_CHECK(seenFrames==g_pairCount);
	TASK_CHECK(groupDuration==g_pairCount);

	// first-section legacy idx1 still points at whole frames
	const ChunkInfo *idx1 = findChunk(chunks,"idx1");
	TASK_CHECK(idx1 != 0);
	uint32_t idx1Entries = idx1->size / 16;
	TASK_CHECK(idx1Entries==g_pairCount);
	for(uint32_t i=0;i<g_pairCount;i++){
		size_t e = idx1->dataStart + i*16;
		TASK_CHECK(isFcc(f,e,"00dc"));
		TASK_CHECK(rd32(f,e+12)==g_pairLens[i][0]+g_pairLens[i][1]);
	}
	return 0;
}

static int layout_sections_and_groups(){
	const string path = tmpPath("layout_sections");
	// small section limit (tens of thousands of bytes) forces AVIX rollover;
	// enough frames to overflow a full 3-DWORD standard index group (1362)
	const uint32_t N = 1400;
	aviwriter_t *w = aviwriter_create();
	aviwriter_openDML(w,1);
	aviwriter_set_field_mode(w,0,1);
	TASK_CHECK(aviwriter_set_video_props(w,0,4,4,(uint32_t)'GPMJ',64,25.0)==1);
	TASK_CHECK(aviwriter_set_audio_props(w,1,1,1,8000,16000,16,2)==1);
	TASK_CHECK(aviwriter_set_max_riff_size(w,65536)==1);
	TASK_CHECK(aviwriter_open(w,path.c_str())==1);

	const uint8_t pcm[4]={2,4,8,16};
	vector<vector<uint8_t> > f0(N), f1(N);
	for(uint32_t i=0;i<N;i++){
		f0[i]=makeField(i,0,6+(i%2));
		f1[i]=makeField(i,1,4+(i%3));
		TASK_CHECK(aviwriter_write_fields(w,0,f0[i].data(),(uint32_t)f0[i].size(),
		                                  f1[i].data(),(uint32_t)f1[i].size(),1)==1);
		TASK_CHECK(aviwriter_write_chunk(w,1,(void*)pcm,sizeof(pcm))==1);
	}
	TASK_CHECK(aviwriter_close(w)==1);
	aviwriter_destroy(w);

	vector<uint8_t> f; TASK_CHECK(readFile(path,f));
	// more than one RIFF section was produced and no frame was split: every
	// AVIX section begins with its own RIFF/AVIX marker
	uint32_t avix = 0;
	for(size_t p=0;p+8<f.size();p++)
		if(isFcc(f,p,"RIFF") && p+12<=f.size() && isFcc(f,p+8,"AVIX")) avix++;
	TASK_CHECK(avix>=1);

	// every section respects the configured limit (headers, chunk padding and
	// closing indexes included): its declared RIFF size must not exceed 65536
	const uint32_t kLimit = 65536;
	vector<RiffSection> sections = findRiffSections(f);
	TASK_CHECK(sections.size() >= 2);
	for(size_t s=0;s<sections.size();s++){
		TASK_CHECK(sections[s].declared <= kLimit);
		TASK_CHECK(sections[s].start + sections[s].extent <= f.size());
	}

	// avih keeps only the first section's video frame count. Section 0 carries
	// a legacy idx1; count its 00dc (video) entries independently of walk.
	vector<ChunkInfo> allCh; walk(f,0,f.size(),allCh);
	uint64_t sec0End = sections[0].start + sections[0].extent;
	const ChunkInfo *idx1Sec = findChunk(allCh,"idx1");
	TASK_CHECK(idx1Sec != 0 &&
	           idx1Sec->start >= sections[0].start && idx1Sec->start < sec0End);
	uint32_t firstSectionVideo = 0;
	uint32_t idx1Entries = idx1Sec->size / 16u;
	for(uint32_t e=0;e<idx1Entries;e++)
		if(isFcc(f, idx1Sec->dataStart + e*16u, "00dc")) firstSectionVideo++;
	TASK_CHECK(firstSectionVideo > 0 && firstSectionVideo < N);
	const ChunkInfo *avihSec = findChunk(allCh,"avih");
	TASK_CHECK(avihSec != 0);
	TASK_CHECK(rd32(f,avihSec->dataStart+16)==firstSectionVideo);

	vector<ChunkInfo> chunks; walk(f,0,f.size(),chunks);

	// ---- video track: 3-DWORD field blocks, at least one group boundary ----
	const ChunkInfo *indx = findChunk(chunks,"indx");
	TASK_CHECK(indx && f[indx->dataStart+2]==AVI_INDEX_2FIELD);
	uint32_t nSuperV = rd32(f,indx->dataStart+4);
	TASK_CHECK(nSuperV>=2); // a full group forced a new block
	uint64_t prevBase = 0; uint32_t seen = 0;
	// a field pair is one chunk: its whole payload must lie in one RIFF section
	auto withinOneSection = [&](uint64_t a, uint64_t b){
		for(size_t k=0;k<sections.size();k++)
			if(a>=sections[k].start && b<=sections[k].start+sections[k].extent) return true;
		return false;
	};
	for(uint32_t s=0;s<nSuperV;s++){
		size_t ep = indx->dataStart + 24 + s*16;
		uint64_t ixOff = rd64(f,ep);
		TASK_CHECK(isFcc(f,(size_t)ixOff,"ix00"));
		size_t hp=(size_t)ixOff+8;
		TASK_CHECK(rd16(f,hp)==3);
		uint32_t nEnt = rd32(f,hp+4);
		uint64_t base = rd64(f,hp+12);
		if(s>0) TASK_CHECK(base!=prevBase); // per-block 64-bit base, not shared
		prevBase = base;
		size_t pp=hp+24;
		for(uint32_t j=0;j<nEnt;j++){
			uint32_t fr=rd32(f,pp), rs=rd32(f,pp+4), fo=rd32(f,pp+8); pp+=12;
			uint64_t frameAbs=base+fr, fieldAbs=base+fo;
			uint32_t fsz=rs&0x7FFFFFFFu;
			TASK_CHECK(frameAbs+fsz<=f.size());
			TASK_CHECK(fieldAbs>frameAbs && fieldAbs<frameAbs+fsz);
			// never split across two AVIX sections
			TASK_CHECK(withinOneSection(frameAbs, frameAbs+fsz));
			uint32_t fi=seen++;
			TASK_CHECK(memcmp(&f[(size_t)frameAbs],f0[fi].data(),f0[fi].size())==0);
			TASK_CHECK(memcmp(&f[(size_t)fieldAbs],f1[fi].data(),f1[fi].size())==0);
		}
	}
	TASK_CHECK(seen==N);

	// ---- audio track: independent 2-DWORD block, its own base -------------
	const ChunkInfo *indxA = findChunk(chunks,"indx",(size_t)(indx-chunks.data())+1);
	TASK_CHECK(indxA != 0);
	TASK_CHECK(f[indxA->dataStart+2]==0); // plain super index subtype
	uint32_t nSuperA = rd32(f,indxA->dataStart+4);
	uint32_t audioSeen = 0;
	for(uint32_t s=0;s<nSuperA;s++){
		size_t ep = indxA->dataStart + 24 + s*16;
		uint64_t ixOff = rd64(f,ep);
		TASK_CHECK(isFcc(f,(size_t)ixOff,"ix01"));
		size_t hp=(size_t)ixOff+8;
		TASK_CHECK(rd16(f,hp)==2);                  // audio stays 2-DWORD
		TASK_CHECK(f[hp+2]==0);
		uint32_t nEnt = rd32(f,hp+4);
		uint64_t base = rd64(f,hp+12);
		size_t pp=hp+24;
		for(uint32_t j=0;j<nEnt;j++){
			uint32_t off=rd32(f,pp), sz=rd32(f,pp+4); pp+=8;
			TASK_CHECK((sz&0x7FFFFFFFu)==sizeof(pcm));
			TASK_CHECK(base+off+sizeof(pcm)<=f.size());
			TASK_CHECK(memcmp(&f[(size_t)(base+off)],pcm,sizeof(pcm))==0);
			audioSeen++;
		}
	}
	TASK_CHECK(audioSeen==N);

	// reader still resolves every field across all sections
	avireader_t *r = avireader_create();
	TASK_CHECK(avireader_open(r,path.c_str())==1);
	vector<uint8_t> out(64);
	for(uint32_t i=0;i<N;i+=137u){
		TASK_CHECK(avireader_read_field(r,i,0,0,out.data(),(uint32_t)out.size())==(int32_t)f0[i].size());
		TASK_CHECK(memcmp(out.data(),f0[i].data(),f0[i].size())==0);
		TASK_CHECK(avireader_read_field(r,i,0,1,out.data(),(uint32_t)out.size())==(int32_t)f1[i].size());
		TASK_CHECK(memcmp(out.data(),f1[i].data(),f1[i].size())==0);
	}
	avireader_destroy(r);
	return 0;
}

// ==========================================================================
// reject group: illegal calls and malformed indexes
// ==========================================================================
static int reject_writer_misuse(){
	const string path = tmpPath("reject_misuse");
	aviwriter_t *w = aviwriter_create();
	aviwriter_openDML(w,1);
	TASK_CHECK(aviwriter_set_field_mode(w,0,1)==1);
	TASK_CHECK(aviwriter_set_video_props(w,0,4,4,(uint32_t)'GPMJ',64,25.0)==1);
	TASK_CHECK(aviwriter_open(w,path.c_str())==1);

	uint8_t a[8]={1,2,3,4,5,6,7,8}, b[6]={9,10,11,12,13,14};
	// legacy single-field video writes are rejected in field mode ...
	TASK_CHECK(aviwriter_write_chunk(w,0,a,sizeof(a))==0);
	TASK_CHECK(aviwriter_write_frame(w,0,a)==0);
	// ... before any chunk/counter advanced: the first valid pair is frame 0
	TASK_CHECK(aviwriter_write_fields(w,0,a,sizeof(a),b,sizeof(b),1)==1);
	// empty fields rejected
	TASK_CHECK(aviwriter_write_fields(w,0,a,0,b,sizeof(b),1)==0);
	TASK_CHECK(aviwriter_write_fields(w,0,a,sizeof(a),b,0,1)==0);
	// null pointers rejected
	TASK_CHECK(aviwriter_write_fields(w,0,0,sizeof(a),b,sizeof(b),1)==0);
	TASK_CHECK(aviwriter_write_fields(w,0,a,sizeof(a),0,sizeof(b),1)==0);
	TASK_CHECK(aviwriter_close(w)==1);
	aviwriter_destroy(w);

	avireader_t *r = avireader_create();
	TASK_CHECK(avireader_open(r,path.c_str())==1);
	uint32_t cnt=99; TASK_CHECK(avireader_get_frame_count(r,0,&cnt)==1 && cnt==1);
	avireader_destroy(r);
	return 0;
}

static int reject_field_requires_opendml(){
	const string path = tmpPath("reject_dml");
	aviwriter_t *w = aviwriter_create();
	aviwriter_openDML(w,0);
	// field mode cannot be enabled on a non-OpenDML writer
	TASK_CHECK(aviwriter_set_field_mode(w,0,1)==0);
	TASK_CHECK(aviwriter_set_video_props(w,0,4,4,0,12,25.0)==1);
	TASK_CHECK(aviwriter_set_frame_count(w,0,2)==1);
	TASK_CHECK(aviwriter_open(w,path.c_str())==1);
	uint8_t a[4]={1,2,3,4}, b[4]={5,6,7,8};
	// field write on a plain OpenDML-disabled writer is rejected
	TASK_CHECK(aviwriter_write_fields(w,0,a,4,b,4,1)==0);
	// ordinary explicit-length chunk writing still works
	TASK_CHECK(aviwriter_write_chunk(w,0,a,4)==1);
	TASK_CHECK(aviwriter_close(w)==1);
	aviwriter_destroy(w);

	avireader_t *r = avireader_create();
	TASK_CHECK(avireader_open(r,path.c_str())==1);
	int32_t isField=1; TASK_CHECK(avireader_is_field_stream(r,0,&isField)==1 && isField==0);
	uint8_t out[16];
	// plain index: field read explicitly unsupported, whole-frame read works
	TASK_CHECK(avireader_read_field(r,0,0,0,out,sizeof(out))==AVILIB_ERR_UNSUPPORTED);
	TASK_CHECK(avireader_read_frame(r,0,0,out)==4 && memcmp(out,a,4)==0);
	avireader_destroy(r);
	return 0;
}

static int reject_section_limits(){
	// limit too small to hold the headers: open fails
	{
		const string path = tmpPath("reject_tiny");
		aviwriter_t *w = aviwriter_create();
		aviwriter_openDML(w,1);
		aviwriter_set_field_mode(w,0,1);
		TASK_CHECK(aviwriter_set_video_props(w,0,4,4,(uint32_t)'GPMJ',64,25.0)==1);
		TASK_CHECK(aviwriter_set_max_riff_size(w,40)==1);
		TASK_CHECK(aviwriter_open(w,path.c_str())==0);
		aviwriter_destroy(w);
	}
	// a frame that can never fit a section is refused, not split
	{
		const string path = tmpPath("reject_frame");
		aviwriter_t *w = aviwriter_create();
		aviwriter_openDML(w,1);
		aviwriter_set_field_mode(w,0,1);
		TASK_CHECK(aviwriter_set_video_props(w,0,4,4,(uint32_t)'GPMJ',64,25.0)==1);
		TASK_CHECK(aviwriter_set_max_riff_size(w,8192)==1);
		TASK_CHECK(aviwriter_open(w,path.c_str())==1);
		// 8000+1000 payload cannot fit even a fresh 8192-byte AVIX section
		vector<uint8_t> big0(8000, 0x5A), big1(1000, 0x6B);
		TASK_CHECK(aviwriter_write_fields(w,0,big0.data(),(uint32_t)big0.size(),
		                                  big1.data(),(uint32_t)big1.size(),1)==0);
		// writer stays usable for a frame that fits
		vector<uint8_t> f0=makeField(0,0,10), f1=makeField(0,1,8);
		TASK_CHECK(aviwriter_write_fields(w,0,f0.data(),(uint32_t)f0.size(),
		                                  f1.data(),(uint32_t)f1.size(),1)==1);
		TASK_CHECK(aviwriter_close(w)==1);
		aviwriter_destroy(w);

		avireader_t *r=avireader_create();
		TASK_CHECK(avireader_open(r,path.c_str())==1);
		uint32_t cnt=0; TASK_CHECK(avireader_get_frame_count(r,0,&cnt)==1 && cnt==1);
		uint8_t out[32];
		TASK_CHECK(avireader_read_field(r,0,0,0,out,sizeof(out))==(int32_t)f0.size());
		TASK_CHECK(memcmp(out,f0.data(),f0.size())==0);
		avireader_destroy(r);
	}
	// configuration after open is rejected
	{
		const string path = tmpPath("reject_late");
		aviwriter_t *w = aviwriter_create();
		TASK_CHECK(aviwriter_set_video_props(w,0,4,4,0,12,25.0)==1);
		TASK_CHECK(aviwriter_set_frame_count(w,0,2)==1);
		TASK_CHECK(aviwriter_open(w,path.c_str())==1);
		TASK_CHECK(aviwriter_set_max_riff_size(w,1024)==0);
		TASK_CHECK(aviwriter_set_field_mode(w,0,1)==0);
		aviwriter_destroy(w);
	}
	return 0;
}

static int reject_bad_cut_point(){
	const string path = tmpPath("reject_cut");
	vector<HandFrame> frames(3);
	for(size_t i=0;i<frames.size();i++){
		frames[i].f0 = makeField((uint32_t)i,0,7);
		frames[i].f1 = makeField((uint32_t)i,1,5);
		frames[i].key = true;
	}
	buildHandAvi(path, frames, /*baseOverride=*/0, /*corruptCut=*/true, /*badEntryIndex=*/1);

	avireader_t *r = avireader_create();
	TASK_CHECK(avireader_open(r,path.c_str())==1);
	int32_t isField=0; TASK_CHECK(avireader_is_field_stream(r,0,&isField)==1 && isField==1);
	uint8_t out[64];

	// frame 0 is legal and reads both fields normally
	TASK_CHECK(avireader_read_field(r,0,0,0,out,sizeof(out))==7);
	TASK_CHECK(memcmp(out,frames[0].f0.data(),7)==0);

	// frame 1 has a cut point outside its frame: range error, no bytes taken
	memset(out,0xEE,sizeof(out));
	TASK_CHECK(avireader_read_field(r,1,0,0,out,sizeof(out))==AVILIB_ERR_RANGE);
	TASK_CHECK(avireader_read_field(r,1,0,1,out,sizeof(out))==AVILIB_ERR_RANGE);
	TASK_CHECK(out[0]==0xEE);

	// whole-frame entry still works (it does not depend on the cut point)
	memset(out,0,0);
	TASK_CHECK(avireader_read_frame(r,1,0,out)==12);
	TASK_CHECK(memcmp(out,frames[1].f0.data(),7)==0);
	TASK_CHECK(memcmp(out+7,frames[1].f1.data(),5)==0);

	// a later, legal frame is still readable after the range error
	TASK_CHECK(avireader_read_field(r,2,0,1,out,sizeof(out))==5);
	TASK_CHECK(memcmp(out,frames[2].f1.data(),5)==0);
	avireader_destroy(r);
	return 0;
}

static int reject_malformed_index(){
	// start from a valid independently built 2-field file, then damage the
	// standard index header bytes; the reader must reject at open time.
	const string base = tmpPath("reject_malformed");
	vector<HandFrame> frames(3);
	for(size_t i=0;i<frames.size();i++){
		frames[i].f0 = makeField((uint32_t)i,0,7);
		frames[i].f1 = makeField((uint32_t)i,1,5);
		frames[i].key = true;
	}
	vector<uint8_t> good = buildHandAvi(base, frames, 0, false, 0);
	TASK_CHECK(!good.empty());

	vector<ChunkInfo> ch; walk(good,0,good.size(),ch);
	const ChunkInfo *ix = findChunk(ch,"ix00");
	TASK_CHECK(ix != 0);
	size_t hp = ix->dataStart;
	uint32_t cb = ix->size;

	auto openOk = [](const string &p){
		avireader_t *r = avireader_create();
		int ok = avireader_open(r,p.c_str());
		avireader_destroy(r);
		return ok == 1;
	};

	// baseline valid file opens
	TASK_CHECK(openOk(base));

	// (1) entry width mismatch: super index says 2-field (3 longs) but the
	// standard index claims 2 longs per entry
	{
		vector<uint8_t> bad = good;
		put16(bad, hp, 2); // wLongsPerEntry := 2
		const string p = tmpPath("reject_malformed_width");
		TASK_CHECK(writeFile(p,bad));
		TASK_CHECK(!openOk(p));
	}
	// (2) declared entries do not fit the cb space (3 longs * n > payload)
	{
		vector<uint8_t> bad = good;
		uint32_t capacity = (cb - 24u) / 12u;
		put32(bad, hp+4, capacity + 100u); // nEntriesInUse beyond the block
		const string p = tmpPath("reject_malformed_count");
		TASK_CHECK(writeFile(p,bad));
		TASK_CHECK(!openOk(p));
	}
	// (3) truncated cb below the fixed header
	{
		vector<uint8_t> bad = good;
		put32(bad, ix->start+4, 8u); // cb smaller than the 24-byte header payload
		const string p = tmpPath("reject_malformed_cb");
		TASK_CHECK(writeFile(p,bad));
		TASK_CHECK(!openOk(p));
	}
	// untouched file still opens: the failures did not corrupt shared state
	TASK_CHECK(openOk(base));
	return 0;
}

// ==========================================================================
// compat group: independently constructed indexes
// ==========================================================================
static int compat_handbuilt_field_index(){
	const string path = tmpPath("compat_hand");
	vector<HandFrame> frames(4);
	for(size_t i=0;i<frames.size();i++){
		frames[i].f0 = makeField((uint32_t)i,0,6+(uint32_t)i); // 6,7,8,9
		frames[i].f1 = makeField((uint32_t)i,1,4);
		frames[i].key = (i != 2); // one non-keyframe
	}
	// deliberately non-zero base: all entry offsets are relative to it
	const uint64_t base = 128;
	vector<uint8_t> raw = buildHandAvi(path, frames, base, false, 0);
	TASK_CHECK(raw.size()>base);

	avireader_t *r = avireader_create();
	TASK_CHECK(avireader_open(r,path.c_str())==1);
	int32_t isField=0; TASK_CHECK(avireader_is_field_stream(r,0,&isField)==1 && isField==1);
	uint32_t cnt=0; TASK_CHECK(avireader_get_frame_count(r,0,&cnt)==1 && cnt==4);
	vector<uint8_t> out(64);
	for(uint32_t i=0;i<4;i++){
		TASK_CHECK(avireader_read_field(r,i,0,0,out.data(),(uint32_t)out.size())==(int32_t)frames[i].f0.size());
		TASK_CHECK(memcmp(out.data(),frames[i].f0.data(),frames[i].f0.size())==0);
		TASK_CHECK(avireader_read_field(r,i,0,1,out.data(),(uint32_t)out.size())==4);
		TASK_CHECK(memcmp(out.data(),frames[i].f1.data(),4)==0);
		// whole frame via the legacy entry
		memset(out.data(),0,out.size());
		TASK_CHECK(avireader_read_frame(r,i,0,out.data())==(int32_t)(frames[i].f0.size()+4));
		TASK_CHECK(memcmp(out.data(),frames[i].f0.data(),frames[i].f0.size())==0);
		TASK_CHECK(memcmp(out.data()+frames[i].f0.size(),frames[i].f1.data(),4)==0);
	}
	avireader_destroy(r);
	return 0;
}

static int compat_plain_idx1(){
	// a plain, non-OpenDML AVI only carries a legacy idx1: there is no
	// per-field boundary, so field reads must be explicitly unsupported.
	// The container is produced by the library writer; the point under test is
	// the reader's behaviour on an index without 2-field records.
	const string path = tmpPath("compat_idx1");
	const uint32_t N = 3;
	vector<vector<uint8_t> > frames(N);
	aviwriter_t *w = aviwriter_create();
	TASK_CHECK(aviwriter_openDML(w,0)==1);
	TASK_CHECK(aviwriter_set_video_props(w,0,4,4,0,16,25.0)==1);
	TASK_CHECK(aviwriter_set_frame_count(w,0,N)==1);
	TASK_CHECK(aviwriter_open(w,path.c_str())==1);
	for(uint32_t i=0;i<N;i++){
		frames[i]=makeField(i,0,10+i);
		TASK_CHECK(aviwriter_write_chunk(w,0,(void*)frames[i].data(),(uint32_t)frames[i].size())==1);
	}
	TASK_CHECK(aviwriter_close(w)==1);
	aviwriter_destroy(w);

	avireader_t *r = avireader_create();
	TASK_CHECK(avireader_open(r,path.c_str())==1);
	int32_t isField=1; TASK_CHECK(avireader_is_field_stream(r,0,&isField)==1 && isField==0);
	uint8_t out[32];
	for(uint32_t i=0;i<N;i++){
		// no per-field boundary in a plain index
		TASK_CHECK(avireader_read_field(r,i,0,0,out,sizeof(out))==AVILIB_ERR_UNSUPPORTED);
		TASK_CHECK(avireader_read_field(r,i,0,1,out,sizeof(out))==AVILIB_ERR_UNSUPPORTED);
		// whole-frame legacy entry keeps working
		memset(out,0,sizeof(out));
		TASK_CHECK(avireader_read_frame(r,i,0,out)==(int32_t)frames[i].size());
		TASK_CHECK(memcmp(out,frames[i].data(),frames[i].size())==0);
	}
	avireader_destroy(r);
	return 0;
}

static int compat_single_frame_and_audio_numbers(){
	// unchanged plain single-frame + audio numeric behaviour (baseline values)
	const string path = tmpPath("compat_plain");
	unsigned char a[12],b[12],pcm[4]={1,23,4,56},out[24]={};
	for(int i=0;i<12;i++){a[i]=(unsigned char)(i+3);b[i]=(unsigned char)(99-i);}
	aviwriter_t *w=aviwriter_create();
	TASK_CHECK(aviwriter_openDML(w,0)==1);
	TASK_CHECK(aviwriter_set_video_props(w,0,2,2,0,12,25.0)==1);
	TASK_CHECK(aviwriter_set_audio_props(w,1,1,1,8000,16000,16,2)==1);
	TASK_CHECK(aviwriter_set_frame_count(w,0,4)==1);
	TASK_CHECK(aviwriter_open(w,path.c_str())==1);
	TASK_CHECK(aviwriter_write_frame(w,0,a)==1);
	TASK_CHECK(aviwriter_write_chunk(w,1,pcm,4)==1);
	TASK_CHECK(aviwriter_write_frame(w,0,b)==1);
	TASK_CHECK(aviwriter_write_chunk(w,1,pcm,4)==1);
	TASK_CHECK(aviwriter_close(w)==1);
	aviwriter_destroy(w);

	avireader_t *r=avireader_create();
	TASK_CHECK(avireader_open(r,path.c_str())==1);
	uint32_t v=0,au=0; int32_t x=0,y=0; double rate=0;
	TASK_CHECK(avireader_get_frame_count(r,0,&v)==1 && v==2);
	TASK_CHECK(avireader_get_frame_count(r,1,&au)==1 && au==2);
	TASK_CHECK(avireader_get_size(r,&x,&y)==1 && x==2 && y==2);
	TASK_CHECK(avireader_get_vrate(r,&rate)==1 && rate>24.999 && rate<25.001);
	TASK_CHECK(avireader_read_frame(r,1,0,out)==12 && memcmp(out,b,12)==0);
	TASK_CHECK(avireader_read_frame(r,0,0,out)==12 && memcmp(out,a,12)==0);
	TASK_CHECK(avireader_read_frame(r,1,1,out)==4 && memcmp(out,pcm,4)==0);
	avireader_destroy(r);
	return 0;
}

const struct task_case task_cases[] = {
	{"fields", "roundtrip",            fields_roundtrip},
	{"fields", "interleaved_audio",    fields_interleaved_audio},
	{"layout", "generated_index",      layout_generated_index},
	{"layout", "sections_and_groups",  layout_sections_and_groups},
	{"reject", "writer_misuse",        reject_writer_misuse},
	{"reject", "requires_opendml",     reject_field_requires_opendml},
	{"reject", "section_limits",       reject_section_limits},
	{"reject", "bad_cut_point",        reject_bad_cut_point},
	{"reject", "malformed_index",      reject_malformed_index},
	{"compat", "handbuilt_field",      compat_handbuilt_field_index},
	{"compat", "plain_idx1",           compat_plain_idx1},
	{"compat", "plain_numbers",        compat_single_frame_and_audio_numbers},
};
const size_t task_case_count = sizeof(task_cases)/sizeof(task_cases[0]);
