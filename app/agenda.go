package app

import (
 "fmt"
 "sort"
 "time"
 rrule "github.com/teambition/rrule-go"
)

type Occurrence struct {
 ID string `json:"id"`
 Person string `json:"person"`
 Place string `json:"place"`
 Start time.Time `json:"start"`
 End time.Time `json:"end"`
}
func meetingSet(m Meeting)(*rrule.Set,error){
 return rrule.StrSliceToRRuleSetInLoc(m.Recurrence,time.UTC)
}
// Agenda returns complete busy intervals with a positive overlap, not clipped fragments.
func (c *Catalog) Agenda(person string,from,to time.Time)([]Occurrence,error){
 if !from.Before(to)||to.Sub(from)>14*24*time.Hour{return nil,fmt.Errorf("invalid agenda range")}
 found:=false;for _,p:=range c.People {if p.ID==person{found=true}}
 if !found{return nil,fmt.Errorf("unknown person")}
 out:=[]Occurrence{}
 for _,m:=range c.Meetings {
  member:=false;for _,p:=range m.People {if p==person{member=true}}
  if !member{continue}
  set,err:=meetingSet(m);if err!=nil{return nil,err}
  duration:=time.Duration(m.Minutes)*time.Minute
  for _,start:=range set.Between(from.Add(-duration),to,true){
   end:=start.Add(duration)
   if start.Before(to)&&end.After(from){out=append(out,Occurrence{m.ID,person,m.Place,start.UTC(),end.UTC()})}
  }
 }
 sort.Slice(out,func(i,j int)bool{if out[i].Start.Equal(out[j].Start){return out[i].ID<out[j].ID};return out[i].Start.Before(out[j].Start)})
 return out,nil
}
