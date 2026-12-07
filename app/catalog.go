package app

import (
 "encoding/json"
 "fmt"
 "io"
 "time"
 _ "time/tzdata"
)

// Catalog is the scheduling application's read-only directory, loaded at startup.
type Catalog struct {
 People []Person `json:"people"`
 Meetings []Meeting `json:"meetings"`
 Transfers map[string]map[string]int `json:"transfers"`
}
type Person struct {
 ID string `json:"id"`
 Zone string `json:"zone"`
 Work []WorkWindow `json:"work"`
}
type WorkWindow struct {
 Day int `json:"day"` // Sunday = 0. Overnight windows belong to this day.
 Start string `json:"start"`
 End string `json:"end"`
}
type Meeting struct {
 ID string `json:"id"`
 People []string `json:"people"`
 Place string `json:"place"`
 Recurrence []string `json:"recurrence"`
 Minutes int `json:"minutes"`
}
func Load(r io.Reader) (*Catalog,error) {
 var c Catalog
 d:=json.NewDecoder(r); d.DisallowUnknownFields()
 if err:=d.Decode(&c);err!=nil{return nil,err}
 ids:=map[string]bool{}
 for _,p:=range c.People {
  if p.ID=="" || ids[p.ID] {return nil,fmt.Errorf("duplicate or empty person")};ids[p.ID]=true
  if _,err:=time.LoadLocation(p.Zone);err!=nil{return nil,err}
  for _,w:=range p.Work {
   a,e:=time.Parse("15:04",w.Start);b,f:=time.Parse("15:04",w.End)
   if e!=nil||f!=nil||w.Day<0||w.Day>6||a.Equal(b){return nil,fmt.Errorf("invalid work window")}
  }
 }
 mids:=map[string]bool{}
 for _,m:=range c.Meetings {
  if m.ID==""||mids[m.ID]||m.Minutes<1||m.Minutes>1440||m.Place==""||len(m.People)==0{return nil,fmt.Errorf("invalid meeting")};mids[m.ID]=true
  for _,p:=range m.People {if !ids[p]{return nil,fmt.Errorf("unknown person %s",p)}}
  if _,err:=meetingSet(m);err!=nil{return nil,err}
 }
 for _,routes:=range c.Transfers {for _,n:=range routes {if n<0||n>180{return nil,fmt.Errorf("invalid transfer")}}}
 return &c,nil
}
