package taskcheck

import (
	"fmt"
	"reflect"
	"testing"
)

type Checks struct {
	t *testing.T
	n int
}

func Run(t *testing.T, fn func(*Checks)) {
	t.Helper()
	c := &Checks{t: t}
	defer func() {
		if c.n == 0 {
			t.Error("zero assertions")
		}
		fmt.Printf("TASK_ASSERT %s %d\n", t.Name(), c.n)
	}()
	fn(c)
}
func (c *Checks) Check(ok bool, msg string) {
	c.t.Helper()
	c.n++
	if !ok {
		c.t.Fatal(msg)
	}
}
func (c *Checks) Equal(actual, expected any) {
	c.t.Helper()
	c.n++
	if !reflect.DeepEqual(actual, expected) {
		c.t.Fatalf("actual=%#v expected=%#v", actual, expected)
	}
}
