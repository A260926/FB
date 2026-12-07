package desk

import (
	"encoding/json"
	"fmt"
	"os"
)

type Person struct {
	Name   string `json:"name"`
	Status string `json:"status"`
}
type Roster struct {
	Title  string   `json:"title"`
	People []Person `json:"people"`
}

func Load(name string) (Roster, error) {
	var r Roster
	b, err := os.ReadFile(name)
	if err != nil {
		return r, err
	}
	if err = json.Unmarshal(b, &r); err != nil {
		return r, err
	}
	if len(r.People) == 0 {
		return r, fmt.Errorf("empty roster")
	}
	return r, nil
}
func (r *Roster) Advance(index int) {
	if index < 0 || index >= len(r.People) {
		return
	}
	if r.People[index].Status == "ready" {
		r.People[index].Status = "busy"
	} else {
		r.People[index].Status = "ready"
	}
}
