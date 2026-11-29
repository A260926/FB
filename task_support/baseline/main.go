package main
import("bytes";"encoding/binary";"fmt";"io";"math";"os";ogg "github.com/jfreymuth/oggvorbis")
func must(ok bool, s string){if !ok{panic(s)}}
func decode(data []byte)([]float32,error){r,e:=ogg.NewReader(bytes.NewBuffer(data));if e!=nil{return nil,e}; var a []float32;p:=make([]float32,113);for i:=0;i<100000;i++{n,e:=r.Read(p);a=append(a,p[:n]...);if e==io.EOF{return a,nil};if e!=nil{return a,e};must(n>0,"no progress")};panic("decode limit")}
func main(){
 b,e:=os.ReadFile("testdata/test.ogg");must(e==nil,"fixture");a,e:=decode(b);must(e==nil&&len(a)==44100,"normal length"); raw,e:=os.ReadFile("testdata/test.raw");must(e==nil&&len(raw)==len(a)*4,"raw length");peak:=0.0;for i,x:=range a{want:=math.Float32frombits(binary.LittleEndian.Uint32(raw[i*4:]));must(math.Abs(float64(x-want))<0.00002,"PCM difference");peak=math.Max(peak,math.Abs(float64(x)))};must(peak>0.01,"nonzero");fmt.Printf("NORMAL frames=%d rate=44100 channels=1 pcm_reference=PASS\n",len(a))
 long,e:=os.ReadFile("testdata/long.ogg");must(e==nil,"long fixture");all,e:=decode(long);must(e==nil&&len(all)==882000,"long normal");fmt.Printf("LONG frames=%d strict=PASS\n",len(all))
 pos:=0;pages:=0;bad:=append([]byte(nil),long...);for pos<len(bad){must(pos+27<=len(bad),"header");seg:=int(bad[pos+26]);body:=0;for _,v:=range bad[pos+27:pos+27+seg]{body+=int(v)};size:=27+seg+body;if pages==5{bad[pos+27+seg+body/2]^=0x40};pages++;pos+=size};must(pages>8,"pages");part,e:=decode(bad);must(e!=nil,"old reader rejects bad CRC");fmt.Printf("CURRENT_GAP prefix_values=%d error=%v pages=%d\n",len(part),e,pages)
}
