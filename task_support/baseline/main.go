package main
import("bytes";"context";"fmt";"io";"github.com/asticode/go-astits")
func must(ok bool){if !ok {panic("baseline mismatch")}}
func main(){
 var b bytes.Buffer
 m:=astits.NewMuxer(context.Background(),&b)
 must(m.AddElementaryStream(astits.PMTElementaryStream{ElementaryPID:0x100,StreamType:astits.StreamTypeH264Video})==nil)
 must(m.AddElementaryStream(astits.PMTElementaryStream{ElementaryPID:0x101,StreamType:astits.StreamTypeAACAudio})==nil)
 m.SetPCRPID(0x100)
 payloads:=[][]byte{bytes.Repeat([]byte{0x71},401),bytes.Repeat([]byte{0x3b},73)}
 for i,p:=range payloads {
  n,e:=m.WriteData(&astits.MuxerData{PID:uint16(0x100+i),PES:&astits.PESData{Header:&astits.PESHeader{OptionalHeader:&astits.PESOptionalHeader{MarkerBits:2,PTSDTSIndicator:astits.PTSDTSIndicatorBothPresent,PTS:&astits.ClockReference{Base:int64(9000+i*1800)},DTS:&astits.ClockReference{Base:int64(7200+i*1800)}}},Data:p}})
  must(e==nil && n>0)
 }
 raw:=b.Bytes();must(len(raw)%188==0)
 d:=astits.NewDemuxer(context.Background(),bytes.NewReader(raw))
 seen:=0
 for {x,e:=d.NextData();if e==astits.ErrNoMorePackets || e==io.EOF {break};must(e==nil);if x.PES!=nil {i:=int(x.PID-0x100);must(i>=0&&i<2);must(bytes.Equal(x.PES.Data,payloads[i]));must(x.PES.Header.OptionalHeader.PTS.Base==int64(9000+i*1800));must(x.PES.Header.OptionalHeader.DTS.Base==int64(7200+i*1800));seen++}}
 must(seen==2)
 fmt.Printf("ASTITS_BASELINE packets=%d PES=%d video_bytes=%d audio_bytes=%d PTS=9000,10800 DTS=7200,9000\n",len(raw)/188,seen,len(payloads[0]),len(payloads[1]))
}
