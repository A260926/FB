package app

import (
 "encoding/json"
 "net/http/httptest"
 "os"
 "testing"
 "time"
)

func TestAgendaBaseline(t *testing.T){
 f,e:=os.Open("../fixtures/catalog.json");if e!=nil{t.Fatal(e)};defer f.Close()
 c,e:=Load(f);if e!=nil{t.Fatal(e)}
 parse:=func(s string)time.Time{v,e:=time.Parse(time.RFC3339,s);if e!=nil{t.Fatal(e)};return v}
 rows,e:=c.Agenda("alice",parse("2025-03-07T00:00:00Z"),parse("2025-03-12T00:00:00Z"));if e!=nil{t.Fatal(e)}
 if len(rows)!=6{t.Fatalf("occurrences %d",len(rows))}
 if rows[0].Start.Format(time.RFC3339)!="2025-03-07T14:00:00Z"||rows[3].Start.Format(time.RFC3339)!="2025-03-10T13:00:00Z"{t.Fatalf("TZID/DST: %+v",rows)}
 if rows[4].Start.Format(time.RFC3339)!="2025-03-10T19:00:00Z"{t.Fatal("RDATE lost")}
 cross,e:=c.Agenda("alice",parse("2025-03-08T00:00:00Z"),parse("2025-03-08T02:00:00Z"));if e!=nil||len(cross)!=1||cross[0].Start.Day()!=7{t.Fatal("overlapping interval lost",cross,e)}
 req:=httptest.NewRequest("GET","/api/agenda?person=bob&from=2025-03-07T00:00:00Z&to=2025-03-12T00:00:00Z",nil)
 rec:=httptest.NewRecorder();Handler(c).ServeHTTP(rec,req)
 var decoded []Occurrence;if e=json.Unmarshal(rec.Body.Bytes(),&decoded);e!=nil||rec.Code!=200||len(decoded)!=5{t.Fatal(rec.Code,rec.Body.String(),e)}
 unknown:=httptest.NewRecorder();Handler(c).ServeHTTP(unknown,httptest.NewRequest("GET","/api/agenda?person=missing&from=2025-03-07T00:00:00Z&to=2025-03-08T00:00:00Z",nil));if unknown.Code!=400{t.Fatal("unknown person accepted")}
 home:=httptest.NewRecorder();Handler(c).ServeHTTP(home,httptest.NewRequest("GET","/",nil));if home.Code!=200||home.Body.Len()<200{t.Fatal("page missing")}
 t.Log("AGENDA_BASELINE checks=9 occurrences=6 HTTP=5")
}
