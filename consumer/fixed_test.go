//go:build tasktarget

package consumer

import (
 "bytes"
 "encoding/json"
 "net/http/httptest"
 "os"
 "testing"
 "time"
 "github.com/teambition/rrule-go/app"
)

func TestFixedSuggestionsConsumer(t *testing.T){
 f,e:=os.Open("../fixtures/catalog.json");if e!=nil{t.Fatal(e)};defer f.Close()
 catalog,e:=app.Load(f);if e!=nil{t.Fatal(e)}
 request:=func(c *app.Catalog,body string)[]map[string]string{
  r:=httptest.NewRecorder();app.Handler(c).ServeHTTP(r,httptest.NewRequest("POST","/api/suggestions",bytes.NewBufferString(body)))
  if r.Code!=200{t.Fatalf("suggestions HTTP %d: %s",r.Code,r.Body.String())}
  var out []map[string]string;if e:=json.Unmarshal(r.Body.Bytes(),&out);e!=nil{t.Fatal(e)};return out
 }
 got:=request(catalog,`{"people":["alice","bob"],"place":"A","from":"2025-03-10T13:30:00Z","to":"2025-03-10T14:30:00Z","minutes":30,"stepMinutes":30,"organizerZone":"America/New_York"}`)
 if len(got)!=2||got[0]["start"]!="2025-03-10T13:30:00Z"||got[1]["end"]!="2025-03-10T14:30:00Z"||got[0]["place"]!="A"{t.Fatalf("normal/same-place: %v",got)}
 // The earlier meeting ends at the query boundary; the later one constrains departure.
 travel:=&app.Catalog{People:[]app.Person{{ID:"p",Zone:"UTC",Work:[]app.WorkWindow{{Day:1,Start:"08:00",End:"18:00"}}}},Transfers:map[string]map[string]int{"A":{"B":20},"B":{"A":35}},Meetings:[]app.Meeting{
  {ID:"before",People:[]string{"p"},Place:"A",Minutes:30,Recurrence:[]string{"RDATE:20250310T130000Z"}},
  {ID:"after",People:[]string{"p"},Place:"A",Minutes:30,Recurrence:[]string{"RDATE:20250310T150000Z"}},
 }}
 got=request(travel,`{"people":["p"],"place":"B","from":"2025-03-10T13:30:00Z","to":"2025-03-10T15:00:00Z","minutes":30,"stepMinutes":15,"organizerZone":"UTC"}`)
 if len(got)!=0{t.Fatalf("no grid point satisfies both directed transfers: %v",got)}
 travel.Meetings[1].Recurrence=[]string{"RDATE:20250310T150500Z"}
 got=request(travel,`{"people":["p"],"place":"B","from":"2025-03-10T13:30:00Z","to":"2025-03-10T15:00:00Z","minutes":30,"stepMinutes":15,"organizerZone":"UTC"}`)
 if len(got)!=1||got[0]["start"]!="2025-03-10T14:00:00Z"{t.Fatalf("exact directional departure gap: %v",got)}
 fold:=&app.Catalog{People:[]app.Person{{ID:"p",Zone:"America/New_York",Work:[]app.WorkWindow{{Day:0,Start:"00:00",End:"04:00"}}}},Transfers:map[string]map[string]int{"A":{}}}
 got=request(fold,`{"people":["p"],"place":"A","from":"2025-11-02T05:00:00Z","to":"2025-11-02T07:00:00Z","minutes":30,"stepMinutes":30,"organizerZone":"America/New_York"}`)
 if len(got)!=4{t.Fatalf("fold candidates %v",got)}
 for i,row:=range got {want:=time.Date(2025,11,2,5,0,0,0,time.UTC).Add(time.Duration(i)*30*time.Minute).Format(time.RFC3339);if row["start"]!=want{t.Fatal("fold identity",row,want)}}
 broken:=httptest.NewRecorder();app.Handler(catalog).ServeHTTP(broken,httptest.NewRequest("POST","/api/suggestions",bytes.NewBufferString(`{"people":["nobody"]}`)));if broken.Code!=400{t.Fatal("invalid request not rejected",broken.Code)}
 t.Log("FIXED_SUGGESTION_CONSUMER checks=10")
}
