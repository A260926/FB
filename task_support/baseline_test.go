package baseline_test

import (
 "bytes"
 "fmt"
 "testing"
 "github.com/Eyevinn/mp4ff/bits"
 "github.com/Eyevinn/mp4ff/mp4"
)
func decode(t *testing.T, data []byte, slice bool) *mp4.Fragment {
 t.Helper()
 var f *mp4.File; var err error
 if slice { f,err=mp4.DecodeFileSR(bits.NewFixedSliceReader(data)) } else { f,err=mp4.DecodeFile(bytes.NewReader(data)) }
 if err!=nil {t.Fatal(err)}
 if len(f.Segments)!=1 || len(f.Segments[0].Fragments)!=1 {t.Fatal("unexpected fragment count")}
 return f.Segments[0].Fragments[0]
}
func full(t *testing.T,f *mp4.Fragment,id uint32) []mp4.FullSample {
 t.Helper(); s,e:=f.GetFullSamples(&mp4.TrexBox{TrackID:id});if e!=nil {t.Fatal(e)};return s
}
func TestExistingInterleavedRoundTrip(t *testing.T) {
 f,e:=mp4.CreateMultiTrackFragment(7,[]uint32{1,2});if e!=nil {t.Fatal(e)}
 type packet struct {id uint32; dts uint64; dur uint32; cto int32; payload string}
 packets:=[]packet{{1,90000,3000,0,"V0"},{2,48000,1600,0,"A0"},{1,93000,3000,3000,"V1"},{2,49600,1600,0,"A1"},{1,96000,3000,-3000,"V2"}}
 for _,p:=range packets {
  e=f.AddFullSampleToTrack(mp4.FullSample{Sample:mp4.Sample{Dur:p.dur,Size:uint32(len(p.payload)),Flags:mp4.SyncSampleFlags,CompositionTimeOffset:p.cto},DecodeTime:p.dts,Data:[]byte(p.payload)},p.id)
  if e!=nil {t.Fatal(e)}
 }
 var b bytes.Buffer;if e=f.Encode(&b);e!=nil {t.Fatal(e)}
 if !bytes.Equal(f.Mdat.Data,[]byte("V0A0V1A1V2")) {t.Fatalf("physical order: %q",f.Mdat.Data)}
 for _,slice:=range []bool{false,true} {
  got:=decode(t,b.Bytes(),slice)
  for _,id:=range []uint32{1,2} {
   samples:=full(t,got,id);i:=0
   for _,p:=range packets {if p.id!=id {continue};if i>=len(samples){t.Fatal("short samples")};s:=samples[i];i++
    if s.DecodeTime!=p.dts || s.Dur!=p.dur || s.CompositionTimeOffset!=p.cto || string(s.Data)!=p.payload {t.Fatalf("track %d sample: %+v",id,s)}
   }
   if i!=len(samples) {t.Fatal("extra samples")}
  }
  v:=full(t,got,1)
  if v[1].PresentationTime()!=96000 || v[2].PresentationTime()!=93000 {t.Fatal("reordering offset lost")}
  if len(got.Moof.Trafs[0].Truns)!=3 || len(got.Moof.Trafs[1].Truns)!=2 {t.Fatal("run interleave lost")}
 }
 fmt.Println("MULTITRACK_RUNS_OK payload=V0A0V1A1V2")
 fmt.Println("SIGNED_CTO_OK DTS=90000,93000,96000 PTS=90000,96000,93000")
}
func TestExistingAppendOrder(t *testing.T) {
 f,e:=mp4.CreateMultiTrackFragment(1,[]uint32{1,2});if e!=nil {t.Fatal(e)}
 for _,p:=range []struct{id uint32;dts uint64;payload string}{{2,48000,"A"},{1,0,"V"}} {
  e=f.AddFullSampleToTrack(mp4.FullSample{Sample:mp4.Sample{Dur:1,Size:1},DecodeTime:p.dts,Data:[]byte(p.payload)},p.id);if e!=nil {t.Fatal(e)}
 }
 var b bytes.Buffer;if e=f.Encode(&b);e!=nil {t.Fatal(e)}
 got:=decode(t,b.Bytes(),false)
 if string(got.Mdat.Data)!="AV" {t.Fatalf("expected caller order, got %q",got.Mdat.Data)}
 fmt.Println("CALLER_ORDER_OBSERVED payload=AV")
}
func TestExistingLargeDecodeTime(t *testing.T) {
 const dts=uint64(1<<54)+17
 f,e:=mp4.CreateFragment(2,1);if e!=nil {t.Fatal(e)}
 f.AddFullSample(mp4.FullSample{Sample:mp4.Sample{Dur:3,Size:1,CompositionTimeOffset:-2},DecodeTime:dts,Data:[]byte{42}})
 var b bytes.Buffer;if e=f.Encode(&b);e!=nil {t.Fatal(e)}
 got:=full(t,decode(t,b.Bytes(),true),1)
 if len(got)!=1 || got[0].DecodeTime!=dts || got[0].CompositionTimeOffset!=-2 {t.Fatal("large timestamp mismatch")}
 fmt.Println("LARGE_TFDT_OK dts=18014398509482001 cto=-2")
}

func TestExistingSidxPresentationObservation(t *testing.T) {
 init:=mp4.CreateEmptyInit();trak:=init.AddEmptyTrack(1000,"video","und")
 var b bytes.Buffer;if e:=init.Encode(&b);e!=nil {t.Fatal(e)}
 for segNr:=0;segNr<2;segNr++ {
  seg:=mp4.NewMediaSegment(); f,e:=mp4.CreateFragment(uint32(segNr+1),trak.Tkhd.TrackID);if e!=nil {t.Fatal(e)}
  for i,cto:=range []int32{20,-10,-10} {
   f.AddFullSample(mp4.FullSample{Sample:mp4.Sample{Dur:10,Size:1,CompositionTimeOffset:cto,Flags:mp4.SyncSampleFlags},DecodeTime:uint64(segNr*30+i*10),Data:[]byte{byte(segNr*3+i)}})
  }
  seg.AddFragment(f);if e:=seg.Encode(&b);e!=nil {t.Fatal(e)}
 }
 f,e:=mp4.DecodeFile(bytes.NewReader(b.Bytes()));if e!=nil {t.Fatal(e)}
 if len(f.Segments)!=2 {t.Fatalf("segments=%d",len(f.Segments))}
 if e=f.UpdateSidx(true,true);e!=nil {t.Fatal(e)}
 if f.Sidx==nil || f.Sidx.EarliestPresentationTime!=20 || len(f.Sidx.SidxRefs)!=2 {t.Fatalf("unexpected existing sidx: %+v",f.Sidx)}
 first,e:=f.Segments[0].Fragments[0].GetFullSamples(&mp4.TrexBox{TrackID:trak.Tkhd.TrackID});if e!=nil {t.Fatal(e)}
 min:=first[0].PresentationTime();for _,s:=range first {if s.PresentationTime()<min {min=s.PresentationTime()}}
 if min!=0 {t.Fatalf("minPTS=%d",min)}
 fmt.Println("SIDX_CURRENT_OBSERVATION firstDecodePTS=20 minPTS=0 indexEPT=20")
}
