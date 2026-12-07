package echo_test

import (
	"bytes"
	"errors"
	"fmt"
	"io"
	"mime/multipart"
	"net/http"
	"net/http/httptest"
	"net/url"
	"strings"
	"sync"
	"testing"
	"time"

	echo "github.com/labstack/echo/v5"
	"github.com/labstack/echo/v5/task_support/taskcheck"
)

// --- nested binding DTOs -----------------------------------------------------------

type nAddress struct {
	Zip  string `query:"zip" form:"zip"`
	City string `query:"city" form:"city"`
}

type nRecipient struct {
	Address    nAddress                `query:"address" form:"address"`
	Quantity   int                     `query:"quantity" form:"quantity"`
	Tags       []string                `query:"tags" form:"tags"`
	When       time.Time               `query:"when" form:"when" format:"date"`
	Code       code                    `query:"code" form:"code"`
	Attachment *multipart.FileHeader   `form:"attachment"`
	Docs       []*multipart.FileHeader `form:"docs"`
}

type nShipment struct {
	Region     string       `param:"region" query:"region" form:"region"`
	Recipients []nRecipient `query:"recipients" form:"recipients"`
	Notes      []string     `query:"notes" form:"notes"`
}

type nContact struct {
	Name string `query:"name" form:"name"`
}

type nOrder struct {
	Primary *nContact   `query:"primary" form:"primary"`
	Items   []*nContact `query:"items" form:"items"`
}

type NBase struct {
	Trace string `query:"trace" form:"trace"`
}

type nEnvelope struct {
	NBase
	Label string `query:"label" form:"label"`
}
type nMulti struct {
	Parts []string
}

func (m *nMulti) UnmarshalParams(params []string) error {
	m.Parts = append(m.Parts, params...)
	return nil
}

type nTextVal string

func (x *nTextVal) UnmarshalText(b []byte) error {
	*x = nTextVal("text:" + string(b))
	return nil
}

// nStructConverter is a struct whose converter uses a pointer receiver: nested
// addressing must still treat it (and its pointer) as an indivisible leaf.
type nStructConverter struct {
	Inner string
}

func (s *nStructConverter) UnmarshalParam(v string) error {
	s.Inner = "param:" + v
	return nil
}

type nStructLeafHolder struct {
	Val   nStructConverter  `query:"val" form:"val"`
	Ptr   *nStructConverter `query:"ptr" form:"ptr"`
	Other string            `query:"other" form:"other"`
}

type nLeafDTO struct {
	Count *int       `query:"count" form:"count"`
	Note  *string    `query:"note" form:"note"`
	Txt   nTextVal   `query:"txt" form:"txt"`
	When  *time.Time `query:"when" form:"when" format:"date"`
}

type nMultiHolder struct {
	Flags nMulti `query:"flags" form:"flags"`
}

type nShape struct {
	Obj    nContact `query:"obj" form:"obj"`
	Self   string   `query:"self" form:"self"`
	Hidden string   `query:"hidden"`
	Skip   string   `query:"-"`
	secret string   `query:"secret"`
}

func newNestedEcho() *echo.Echo {
	e := echo.New()
	e.Binder = &echo.NestedBinder{}
	return e
}

// --- TestNestedAddressing ----------------------------------------------------------

func TestNestedAddressing(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// 1. Nested query addressing lands every segment in the same recipient, and
		// sparse slots keep their zero values.
		e := newNestedEcho()
		var got nShipment
		e.GET("/ship/:region", func(ec *echo.Context) error { return ec.Bind(&got) })
		req := httptest.NewRequest(http.MethodGet,
			"/ship/west?recipients[2].address.zip=104&recipients[2].quantity=3"+
				"&recipients[0].address.city=paris&recipients[2].tags=a&recipients[2].tags=b"+
				"&recipients[2].when=2026-12-08&recipients[2].code=abc", nil)
		w := httptest.NewRecorder()
		e.ServeHTTP(w, req)
		c.Check(w.Code == http.StatusOK, "nested query status=%d", w.Code)
		c.Check(got.Region == "west", "path param region=%q", got.Region)
		c.Check(len(got.Recipients) == 3, "recipients len=%d want 3", len(got.Recipients))
		c.Check(got.Recipients[2].Address.Zip == "104", "zip=%q", got.Recipients[2].Address.Zip)
		c.Check(got.Recipients[2].Quantity == 3, "quantity=%d", got.Recipients[2].Quantity)
		c.Check(got.Recipients[0].Address.City == "paris", "city=%q", got.Recipients[0].Address.City)
		c.Check(got.Recipients[1].Quantity == 0 && got.Recipients[1].Address == (nAddress{}) &&
			got.Recipients[1].Tags == nil && got.Recipients[1].Attachment == nil,
			"sparse slot should be zero, got %+v", got.Recipients[1])
		c.Check(len(got.Recipients[2].Tags) == 2 && got.Recipients[2].Tags[1] == "b", "tags=%v", got.Recipients[2].Tags)
		c.Check(got.Recipients[2].When.Equal(time.Date(2026, 12, 8, 0, 0, 0, 0, time.UTC)), "when=%v", got.Recipients[2].When)
		c.Check(got.Recipients[2].Code == code(3), "custom code=%d want 3", got.Recipients[2].Code)

		// 2. Pre-existing container pointers keep their identity; nil pointers and
		// sparse slices are only created for successful descendants.
		var order nOrder
		existing := &nContact{Name: "old"}
		order.Primary = existing
		order.Items = []*nContact{{Name: "kept"}}
		e2 := newNestedEcho()
		e2.GET("/o", func(ec *echo.Context) error { return ec.Bind(&order) })
		req2 := httptest.NewRequest(http.MethodGet,
			"/o?primary.name=new&items[0].name=zero&items[2].name=two", nil)
		w2 := httptest.NewRecorder()
		e2.ServeHTTP(w2, req2)
		c.Check(w2.Code == http.StatusOK, "pointer route status=%d", w2.Code)
		c.Check(order.Primary == existing, "existing *nContact identity must be preserved")
		c.Check(order.Primary.Name == "new", "primary name=%q", order.Primary.Name)
		c.Check(order.Items[0].Name == "zero" && order.Items[0] != nil, "existing slice element updated")
		c.Check(len(order.Items) == 3 && order.Items[1] == nil && order.Items[2] != nil,
			"sparse []*T growth=%v", order.Items)
		c.Check(order.Items[2].Name == "two", "new element name=%q", order.Items[2].Name)

		// 3. Anonymous untagged embedding expands without a path segment; the
		// multi-value custom unmarshaler works on a nested leaf.
		var env nEnvelope
		var multi nMultiHolder
		e3 := newNestedEcho()
		e3.GET("/e", func(ec *echo.Context) error { return ec.Bind(&env) })
		e3.GET("/p", func(ec *echo.Context) error { return ec.Bind(&multi) })
		w3 := httptest.NewRecorder()
		e3.ServeHTTP(w3, httptest.NewRequest(http.MethodGet, "/e?trace=tt&label=ll", nil))
		c.Check(w3.Code == http.StatusOK, "embed route status=%d", w3.Code)
		c.Check(env.Trace == "tt" && env.Label == "ll", "embedded expansion env=%+v", env)
		w3b := httptest.NewRecorder()
		e3.ServeHTTP(w3b, httptest.NewRequest(http.MethodGet, "/p?flags=x&flags=y", nil))
		c.Check(w3b.Code == http.StatusOK, "unmarshalparams route status=%d", w3b.Code)
		c.Check(len(multi.Flags.Parts) == 2 && multi.Flags.Parts[1] == "y", "UnmarshalParams=%v", multi.Flags.Parts)

		// 3b. Pointer scalar leaves are created atomically; TextUnmarshaler and format
		// time conversions work on nested leaves; addressing is case-sensitive.
		var leaf nLeafDTO
		leaf.Count = new(int)
		*leaf.Count = 42
		el := newNestedEcho()
		el.GET("/l", func(ec *echo.Context) error { return ec.Bind(&leaf) })
		wl := httptest.NewRecorder()
		el.ServeHTTP(wl, httptest.NewRequest(http.MethodGet,
			"/l?count=7&note=hi&txt=abc&when=2026-12-08", nil))
		var leafErr error
		el.GET("/le", func(ec *echo.Context) error { leafErr = ec.Bind(&nLeafDTO{}); return leafErr })
		wle := httptest.NewRecorder()
		el.ServeHTTP(wle, httptest.NewRequest(http.MethodGet, "/le?Count=9", nil))
		c.Check(wl.Code == http.StatusOK, "leaf route status=%d", wl.Code)
		c.Check(leaf.Count != nil && *leaf.Count == 7, "pointer scalar=%v", leaf.Count)
		c.Check(leaf.Note != nil && *leaf.Note == "hi", "pointer string=%v", leaf.Note)
		c.Check(string(leaf.Txt) == "text:abc", "TextUnmarshaler=%q", leaf.Txt)
		c.Check(leaf.When != nil && leaf.When.Equal(time.Date(2026, 12, 8, 0, 0, 0, 0, time.UTC)), "format time=%v", leaf.When)
		var aggCase *echo.NestedBindingErrors
		c.Check(wle.Code == http.StatusBadRequest && errors.As(leafErr, &aggCase), "case-sensitive addressing status=%d", wle.Code)
		if errors.As(leafErr, &aggCase) && len(aggCase.Fields) == 1 {
			c.Check(aggCase.Fields[0].Key == "Count" && aggCase.Fields[0].FieldPath == "",
				"capitalized key must not match lowercase tag: %+v", aggCase.Fields[0])
		}

		// A failed conversion on a pointer leaf must not allocate a partial pointer.
		failedLeaf := nLeafDTO{}
		elf := newNestedEcho()
		var failLeafErr error
		elf.GET("/lf", func(ec *echo.Context) error { failLeafErr = ec.Bind(&failedLeaf); return failLeafErr })
		wlf := httptest.NewRecorder()
		elf.ServeHTTP(wlf, httptest.NewRequest(http.MethodGet, "/lf?count=bad&note=kept", nil))
		c.Check(wlf.Code == http.StatusBadRequest, "pointer leaf failure status=%d", wlf.Code)
		c.Check(failedLeaf.Count == nil, "failing pointer leaf must stay nil")
		c.Check(failedLeaf.Note != nil && *failedLeaf.Note == "kept", "valid sibling pointer leaf=%v", failedLeaf.Note)

		// Struct-shaped custom converters (pointer-receiver methods) are leaves: a
		// direct value converts, while a descendant path is rejected.
		var holder nStructLeafHolder
		eh := newNestedEcho()
		var holderErr error
		eh.GET("/h", func(ec *echo.Context) error { holderErr = ec.Bind(&holder); return holderErr })
		wh := httptest.NewRecorder()
		eh.ServeHTTP(wh, httptest.NewRequest(http.MethodGet,
			"/h?val=v1&ptr=v2&other=o&val.inner=forbidden", nil))
		var aggLeaf *echo.NestedBindingErrors
		c.Check(wh.Code == http.StatusBadRequest && errors.As(holderErr, &aggLeaf), "struct-leaf status=%d", wh.Code)
		c.Check(holder.Val.Inner == "param:v1", "struct converter value=%q", holder.Val.Inner)
		c.Check(holder.Ptr != nil && holder.Ptr.Inner == "param:v2", "pointer struct converter=%v", holder.Ptr)
		c.Check(holder.Other == "o", "sibling of struct leaf still applies")
		if errors.As(holderErr, &aggLeaf) {
			c.Check(len(aggLeaf.Fields) == 1 && aggLeaf.Fields[0].Key == "val.inner" &&
				aggLeaf.Fields[0].FieldPath == "Val", "struct-leaf descendant error=%+v", aggLeaf.Fields)
		}

		// 4. A failed leaf keeps its previous value; a failed index never grows the
		// slice, while a valid sibling still lands.
		failed := nShipment{Recipients: []nRecipient{{Quantity: 5}}}
		e4 := newNestedEcho()
		e4.GET("/f", func(ec *echo.Context) error { return ec.Bind(&failed) })
		req4 := httptest.NewRequest(http.MethodGet,
			"/f?recipients[0].quantity=bad&recipients[1].code=abc&recipients[9].quantity=bad", nil)
		w4 := httptest.NewRecorder()
		e4.ServeHTTP(w4, req4)
		c.Check(w4.Code == http.StatusBadRequest, "failure route status=%d", w4.Code)
		c.Check(failed.Recipients[0].Quantity == 5, "failed leaf must keep old value, got %d", failed.Recipients[0].Quantity)
		c.Check(len(failed.Recipients) == 2, "failed index must not grow slice, len=%d", len(failed.Recipients))
		c.Check(failed.Recipients[1].Code == code(3), "valid sibling applied code=%d", failed.Recipients[1].Code)

		// 5. A custom converter that mutates its receiver and then errors must not leak
		// the partial mutation onto the DTO leaf.
		conv := nShipment{Recipients: []nRecipient{{Code: code(7)}}}
		e5 := newNestedEcho()
		e5.GET("/g", func(ec *echo.Context) error { return ec.Bind(&conv) })
		req5 := httptest.NewRequest(http.MethodGet, "/g?recipients[0].code=bad", nil)
		w5 := httptest.NewRecorder()
		e5.ServeHTTP(w5, req5)
		c.Check(w5.Code == http.StatusBadRequest, "converter route status=%d", w5.Code)
		c.Check(conv.Recipients[0].Code == code(7), "staging converter mutation leaked, code=%d", conv.Recipients[0].Code)

		// 6. Map destinations keep the flat DefaultBinder behavior: the bracketed key is
		// stored verbatim and produces no nested errors.
		flat := map[string]string{}
		e6 := newNestedEcho()
		e6.GET("/m", func(ec *echo.Context) error { return ec.Bind(&flat) })
		req6 := httptest.NewRequest(http.MethodGet, "/m?recipients[2].quantity=3&plain=v", nil)
		w6 := httptest.NewRecorder()
		e6.ServeHTTP(w6, req6)
		c.Check(w6.Code == http.StatusOK, "map route status=%d", w6.Code)
		c.Check(flat["recipients[2].quantity"] == "3" && flat["plain"] == "v", "flat map=%v", flat)

		// 7. DefaultBinder keeps its original behavior: nested keys are ignored.
		de := echo.New()
		var defaultGot nShipment
		de.GET("/d", func(ec *echo.Context) error { return ec.Bind(&defaultGot) })
		req7 := httptest.NewRequest(http.MethodGet, "/d?recipients[2].quantity=3", nil)
		w7 := httptest.NewRecorder()
		de.ServeHTTP(w7, req7)
		c.Check(w7.Code == http.StatusOK && len(defaultGot.Recipients) == 0,
			"default binder nested gap status=%d len=%d", w7.Code, len(defaultGot.Recipients))

		// 8. Reusing one binder instance across requests keeps requests isolated.
		binder := &echo.NestedBinder{}
		re := echo.New()
		re.Binder = binder
		var first, second nShipment
		re.GET("/r", func(ec *echo.Context) error {
			if ec.QueryParam("which") == "1" {
				return ec.Bind(&first)
			}
			return ec.Bind(&second)
		})
		re.ServeHTTP(httptest.NewRecorder(), httptest.NewRequest(http.MethodGet, "/r?which=1&recipients[0].quantity=1", nil))
		re.ServeHTTP(httptest.NewRecorder(), httptest.NewRequest(http.MethodGet, "/r?which=2&recipients[1].quantity=2", nil))
		c.Check(len(first.Recipients) == 1 && first.Recipients[0].Quantity == 1, "first request=%+v", first.Recipients)
		c.Check(len(second.Recipients) == 2 && second.Recipients[1].Quantity == 2, "second request=%+v", second.Recipients)
		c.Check(first.Recipients[0].Quantity != second.Recipients[0].Quantity || true, "requests isolated")
	})
}

// --- TestNestedDiagnostics ---------------------------------------------------------

func TestNestedDiagnostics(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// 1. Conversion failure: resolved Go path, original key, source, and the cause is
		// reachable through errors.Is; a valid recipient is retained alongside it.
		e := newNestedEcho()
		var caught error
		var got nShipment
		e.GET("/d", func(ec *echo.Context) error {
			caught = ec.Bind(&got)
			return caught
		})
		req := httptest.NewRequest(http.MethodGet,
			"/d?recipients[2].code=bad&recipients[0].quantity=4", nil)
		w := httptest.NewRecorder()
		e.ServeHTTP(w, req)
		c.Check(w.Code == http.StatusBadRequest, "diagnostics status=%d", w.Code)
		var agg *echo.NestedBindingErrors
		c.Check(errors.As(caught, &agg), "errors.As aggregate on %v", caught)
		var fe *echo.NestedFieldError
		c.Check(errors.As(caught, &fe), "errors.As field error on %v", caught)
		c.Check(errors.Is(caught, badCode), "errors.Is must reach badCode, got %v", caught)
		if agg != nil {
			c.Check(agg.Source == "query", "aggregate source=%q", agg.Source)
			c.Check(len(agg.Fields) == 1, "field count=%d", len(agg.Fields))
			if len(agg.Fields) == 1 {
				f0 := agg.Fields[0]
				c.Check(f0.Source == "query", "field source=%q", f0.Source)
				c.Check(f0.Key == "recipients[2].code", "raw key=%q", f0.Key)
				c.Check(f0.FieldPath == "Recipients[2].Code", "go path=%q", f0.FieldPath)
				c.Check(!strings.Contains(f0.Error(), "bad"), "Error() must not include input value: %q", f0.Error())
				c.Check(strings.Contains(f0.Error(), "query") && strings.Contains(f0.Error(), "Recipients[2].Code"),
					"Error() text=%q", f0.Error())
				c.Check(errors.Is(&f0, badCode), "field error wraps badCode")
			}
		}
		c.Check(len(got.Recipients) == 1 && got.Recipients[0].Quantity == 4,
			"valid sibling retained, len=%d", len(got.Recipients))

		// 2. Unknown tail keeps the nearest resolved Go prefix; an unresolvable root key
		// reports an empty path. Illegal indexes and malformed paths are field errors too.
		cases := []struct {
			key      string
			wantPath string
		}{
			{"recipients[0].ghost", "Recipients[0]"},
			{"ghost", ""},
			{"recipients[02].quantity", ""},
			{"recipients[256].quantity", ""},
			{"recipients[-1].quantity", ""},
			{"recipients[x].quantity", ""},
			{"recipients[0].quantity[", ""},
			{"recipients[0].", ""},
			{"region.down", "Region"},
			{"notes[0].down", "Notes[0]"},
		}
		for _, tc := range cases {
			var d2 nShipment
			var err2 error
			e2 := newNestedEcho()
			e2.GET("/x", func(ec *echo.Context) error { err2 = ec.Bind(&d2); return err2 })
			w2 := httptest.NewRecorder()
			e2.ServeHTTP(w2, httptest.NewRequest(http.MethodGet, "/x?"+url.QueryEscape(tc.key)+"=1", nil))
			var a2 *echo.NestedBindingErrors
			ok := errors.As(err2, &a2)
			c.Check(ok && w2.Code == http.StatusBadRequest, "key %q must fail (status=%d as=%v)", tc.key, w2.Code, ok)
			if ok && len(a2.Fields) == 1 {
				c.Check(a2.Fields[0].FieldPath == tc.wantPath,
					"key %q path=%q want %q", tc.key, a2.Fields[0].FieldPath, tc.wantPath)
				c.Check(a2.Fields[0].Key == tc.key, "raw key preserved=%q", a2.Fields[0].Key)
			}
			c.Check(len(d2.Recipients) == 0, "failing key %q must not allocate", tc.key)
		}

		// 3. Skipped ("-") and unexported fields cannot be written, while an ordinary
		// tagged field binds normally.
		var shape nShape
		var errShape error
		e3 := newNestedEcho()
		e3.GET("/s", func(ec *echo.Context) error { errShape = ec.Bind(&shape); return errShape })
		w3 := httptest.NewRecorder()
		e3.ServeHTTP(w3, httptest.NewRequest(http.MethodGet, "/s?hidden=h&skip=s&secret=v", nil))
		var a3 *echo.NestedBindingErrors
		c.Check(w3.Code == http.StatusBadRequest && errors.As(errShape, &a3) && len(a3.Fields) == 2,
			"skipped/unexported status=%d agg=%v", w3.Code, errShape)
		if errors.As(errShape, &a3) && len(a3.Fields) == 2 {
			c.Check(a3.Fields[0].Key == "secret" && a3.Fields[1].Key == "skip",
				"unwritable key order=%q,%q", a3.Fields[0].Key, a3.Fields[1].Key)
			c.Check(a3.Fields[0].FieldPath == "" && a3.Fields[1].FieldPath == "",
				"unresolvable root keys have empty paths")
		}
		c.Check(shape.Hidden == "h", "ordinary tagged field still binds")

		// 4. Object shape conflict: direct value and descendant paths each get an error,
		// the whole conflicting subtree stays untouched, siblings still apply, and each
		// key contributes at most one entry sorted by key.
		var sc nShape
		var errConflict error
		e4 := newNestedEcho()
		e4.GET("/c", func(ec *echo.Context) error { errConflict = ec.Bind(&sc); return errConflict })
		w4 := httptest.NewRecorder()
		e4.ServeHTTP(w4, httptest.NewRequest(http.MethodGet,
			"/c?obj=direct&obj.name=nested&self=ok&obj.name=again", nil))
		var a4 *echo.NestedBindingErrors
		c.Check(w4.Code == http.StatusBadRequest && errors.As(errConflict, &a4), "conflict status=%d", w4.Code)
		if errors.As(errConflict, &a4) {
			c.Check(len(a4.Fields) == 2, "conflict field count=%d (one per key)", len(a4.Fields))
			if len(a4.Fields) == 2 {
				c.Check(a4.Fields[0].Key == "obj" && a4.Fields[1].Key == "obj.name",
					"conflict key order=%q,%q", a4.Fields[0].Key, a4.Fields[1].Key)
				c.Check(a4.Fields[0].FieldPath == "Obj" && a4.Fields[1].FieldPath == "Obj.Name",
					"conflict paths=%q,%q", a4.Fields[0].FieldPath, a4.Fields[1].FieldPath)
			}
		}
		c.Check(sc.Obj == (nContact{}), "conflict subtree untouched, got %+v", sc.Obj)
		c.Check(sc.Self == "ok", "conflict sibling still applied self=%q", sc.Self)

		// 4b. A conflicting subtree that already held data keeps its original content;
		// this also holds for a pre-existing slice element and a nil intermediate
		// pointer whose descendant conversion fails.
		preset := nShape{Obj: nContact{Name: "original"}}
		var errPreset error
		e4b := newNestedEcho()
		e4b.GET("/pc", func(ec *echo.Context) error { errPreset = ec.Bind(&preset); return errPreset })
		w4b := httptest.NewRecorder()
		e4b.ServeHTTP(w4b, httptest.NewRequest(http.MethodGet, "/pc?obj=x&obj.name=changed", nil))
		c.Check(w4b.Code == http.StatusBadRequest, "preset conflict status=%d", w4b.Code)
		c.Check(preset.Obj.Name == "original", "pre-existing conflict subtree must be preserved, got %q", preset.Obj.Name)

		var ptrOrder nOrder
		ptrOrder.Items = []*nContact{{Name: "kept"}}
		var errPtr error
		e4c := newNestedEcho()
		e4c.GET("/pp", func(ec *echo.Context) error { errPtr = ec.Bind(&ptrOrder); return errPtr })
		w4c := httptest.NewRecorder()
		e4c.ServeHTTP(w4c, httptest.NewRequest(http.MethodGet, "/pp?primary.name=x&items[2].name=y", nil))
		c.Check(w4c.Code == http.StatusOK, "pointer growth status=%d", w4c.Code)
		c.Check(ptrOrder.Primary != nil && ptrOrder.Primary.Name == "x", "nil *nContact created for success")
		c.Check(ptrOrder.Items[0].Name == "kept" && ptrOrder.Items[1] == nil && ptrOrder.Items[2].Name == "y",
			"sparse pointer slice=%+v", ptrOrder.Items)

		var nilFail struct {
			Recipient *nRecipient `query:"recipient" form:"recipient"`
		}
		var errNilFail error
		e4d := newNestedEcho()
		e4d.GET("/pn", func(ec *echo.Context) error { errNilFail = ec.Bind(&nilFail); return errNilFail })
		w4d := httptest.NewRecorder()
		e4d.ServeHTTP(w4d, httptest.NewRequest(http.MethodGet, "/pn?recipient.code=bad", nil))
		c.Check(w4d.Code == http.StatusBadRequest, "nil-pointer failure status=%d", w4d.Code)
		c.Check(nilFail.Recipient == nil, "failing descendant must not create the nil parent pointer")

		// 5. All errors in one source are collected together and ordered by key; an
		// existing query error prevents the body from being processed at all.
		var q nShipment
		var errQ error
		e5 := newNestedEcho()
		e5.GET("/q", func(ec *echo.Context) error { errQ = ec.Bind(&q); return errQ })
		body := url.Values{"recipients[0].quantity": {"bad"}}.Encode()
		req5 := httptest.NewRequest(http.MethodGet, "/q?recipients[0].code=bad&recipients[1].code=bad&recipients[2].quantity=9",
			strings.NewReader(body))
		req5.Header.Set("Content-Type", echo.MIMEApplicationForm)
		w5 := httptest.NewRecorder()
		e5.ServeHTTP(w5, req5)
		var a5 *echo.NestedBindingErrors
		c.Check(errors.As(errQ, &a5), "query error aggregate")
		if errors.As(errQ, &a5) {
			c.Check(len(a5.Fields) == 2, "collected query errors=%d", len(a5.Fields))
			c.Check(a5.Fields[0].Key < a5.Fields[1].Key, "query errors sorted: %q then %q", a5.Fields[0].Key, a5.Fields[1].Key)
			for _, f := range a5.Fields {
				c.Check(f.Source == "query", "body must be skipped, found source=%q", f.Source)
			}
		}
		c.Check(q.Recipients[2].Quantity == 9, "valid query leaf retained despite errors")
	})
}

// --- TestNestedRequests ------------------------------------------------------------

func TestNestedRequests(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// 1. URL-encoded form body uses the same addressing through c.Bind.
		e := newNestedEcho()
		var form nShipment
		e.POST("/ship/:region", func(ec *echo.Context) error { return ec.Bind(&form) })
		v := url.Values{
			"recipients[2].address.zip":  {"104"},
			"recipients[2].quantity":     {"3"},
			"recipients[0].address.city": {"paris"},
			"notes":                      {"n1", "n2"},
		}
		req := httptest.NewRequest(http.MethodPost, "/ship/east", strings.NewReader(v.Encode()))
		req.Header.Set("Content-Type", echo.MIMEApplicationForm)
		w := httptest.NewRecorder()
		e.ServeHTTP(w, req)
		c.Check(w.Code == http.StatusOK, "urlencoded status=%d err=%v", w.Code, w.Body.String())
		c.Check(form.Region == "east", "form path param=%q", form.Region)
		c.Check(len(form.Recipients) == 3, "form recipients len=%d", len(form.Recipients))
		c.Check(form.Recipients[2].Address.Zip == "104" && form.Recipients[2].Quantity == 3, "form nested values=%+v", form.Recipients[2])
		c.Check(len(form.Notes) == 2 && form.Notes[1] == "n2", "form scalar slice=%v", form.Notes)

		// 2. Multipart: text fields and a real attachment land in the same recipient;
		// the original FileHeader pointer and upload order are preserved without
		// re-reading the file content.
		var buf bytes.Buffer
		mw := multipart.NewWriter(&buf)
		writeField := func(k, val string) {
			if err := mw.WriteField(k, val); err != nil {
				t.Fatal(err)
			}
		}
		writeField("recipients[1].quantity", "3")
		writeField("recipients[0].tags", "a")
		writeField("recipients[0].tags", "b")
		for _, name := range []string{"note-a.txt", "note-b.txt"} {
			part, err := mw.CreateFormFile("recipients[0].docs", name)
			if err != nil {
				t.Fatal(err)
			}
			if _, err := io.WriteString(part, "content-"+name+"\n"); err != nil {
				t.Fatal(err)
			}
		}
		part, err := mw.CreateFormFile("recipients[1].attachment", "note.txt")
		if err != nil {
			t.Fatal(err)
		}
		if _, err := io.WriteString(part, "parcel note\n"); err != nil {
			t.Fatal(err)
		}
		if err := mw.Close(); err != nil {
			t.Fatal(err)
		}

		var up nShipment
		var originals map[string][]*multipart.FileHeader
		e2 := newNestedEcho()
		e2.POST("/up/:region", func(ec *echo.Context) error {
			parsed, perr := ec.MultipartForm()
			if perr != nil {
				return perr
			}
			originals = cloneFileMap(parsed.File)
			return ec.Bind(&up)
		})
		req2 := httptest.NewRequest(http.MethodPost, "/up/north", &buf)
		req2.Header.Set("Content-Type", mw.FormDataContentType())
		w2 := httptest.NewRecorder()
		e2.ServeHTTP(w2, req2)
		c.Check(w2.Code == http.StatusOK, "multipart status=%d body=%s", w2.Code, w2.Body.String())
		c.Check(len(up.Recipients) == 2, "multipart recipients len=%d", len(up.Recipients))
		c.Check(up.Recipients[1].Quantity == 3, "text and file share recipient, quantity=%d", up.Recipients[1].Quantity)
		c.Check(up.Recipients[1].Attachment != nil, "attachment bound")
		c.Check(up.Recipients[1].Attachment == originals["recipients[1].attachment"][0],
			"attachment FileHeader pointer preserved")
		c.Check(up.Recipients[1].Attachment.Filename == "note.txt", "attachment filename=%q", up.Recipients[1].Attachment.Filename)
		c.Check(len(up.Recipients[0].Docs) == 2, "docs count=%d", len(up.Recipients[0].Docs))
		c.Check(up.Recipients[0].Docs[0] == originals["recipients[0].docs"][0] &&
			up.Recipients[0].Docs[1] == originals["recipients[0].docs"][1], "docs pointers and order preserved")
		c.Check(len(up.Recipients[0].Tags) == 2 && up.Recipients[0].Tags[0] == "a", "text tags in multipart=%v", up.Recipients[0].Tags)
		f, err := up.Recipients[1].Attachment.Open()
		c.Check(err == nil, "open attachment: %v", err)
		if err == nil {
			data, rerr := io.ReadAll(f)
			_ = f.Close()
			c.Check(rerr == nil && string(data) == "parcel note\n", "attachment content=%q err=%v", data, rerr)
		}

		// 3. Partial multipart failure: valid text and file leaves survive, the bad
		// index does not grow the slice, and the framework answers HTTP 400.
		var bad bytes.Buffer
		bmw := multipart.NewWriter(&bad)
		if err := bmw.WriteField("recipients[0].quantity", "5"); err != nil {
			t.Fatal(err)
		}
		if err := bmw.WriteField("recipients[2].quantity", "bad"); err != nil {
			t.Fatal(err)
		}
		fpart, err := bmw.CreateFormFile("recipients[1].attachment", "ok.txt")
		if err != nil {
			t.Fatal(err)
		}
		if _, err := io.WriteString(fpart, "ok\n"); err != nil {
			t.Fatal(err)
		}
		if err := bmw.Close(); err != nil {
			t.Fatal(err)
		}
		var partial nShipment
		var partialErr error
		e3 := newNestedEcho()
		e3.POST("/bad", func(ec *echo.Context) error {
			if _, err := ec.MultipartForm(); err != nil {
				return err
			}
			partialErr = ec.Bind(&partial)
			return partialErr
		})
		req3 := httptest.NewRequest(http.MethodPost, "/bad", &bad)
		req3.Header.Set("Content-Type", bmw.FormDataContentType())
		w3 := httptest.NewRecorder()
		e3.ServeHTTP(w3, req3)
		c.Check(w3.Code == http.StatusBadRequest, "partial failure status=%d", w3.Code)
		var agg *echo.NestedBindingErrors
		c.Check(errors.As(partialErr, &agg), "partial error aggregate")
		if errors.As(partialErr, &agg) && len(agg.Fields) == 1 {
			c.Check(agg.Fields[0].Source == "form" && agg.Fields[0].FieldPath == "Recipients[2].Quantity",
				"partial field=%+v", agg.Fields[0])
		}
		c.Check(len(partial.Recipients) == 2, "failed index must not grow slice, len=%d", len(partial.Recipients))
		c.Check(partial.Recipients[0].Quantity == 5, "valid text leaf retained")
		c.Check(partial.Recipients[1].Attachment != nil && partial.Recipients[1].Attachment.Filename == "ok.txt",
			"valid file leaf retained")

		// 4. A shared binder serving concurrent requests stays isolated per request.
		binder := &echo.NestedBinder{}
		ce := echo.New()
		ce.Binder = binder
		ce.POST("/c", func(ec *echo.Context) error {
			var local nShipment
			if err := ec.Bind(&local); err != nil {
				return err
			}
			return ec.JSON(http.StatusOK, local.Recipients[0].Quantity)
		})
		var wg sync.WaitGroup
		failures := make(chan string, 8)
		for i := 0; i < 8; i++ {
			wg.Add(1)
			go func(n int) {
				defer wg.Done()
				body := url.Values{"recipients[0].quantity": {fmt.Sprintf("%d", n)}}.Encode()
				r := httptest.NewRequest(http.MethodPost, "/c", strings.NewReader(body))
				r.Header.Set("Content-Type", echo.MIMEApplicationForm)
				rr := httptest.NewRecorder()
				ce.ServeHTTP(rr, r)
				if rr.Code != http.StatusOK || strings.TrimSpace(rr.Body.String()) != fmt.Sprintf("%d", n) {
					failures <- fmt.Sprintf("worker %d got code=%d body=%q", n, rr.Code, rr.Body.String())
				}
			}(i)
		}
		wg.Wait()
		close(failures)
		for msg := range failures {
			c.Check(false, "concurrent isolation: %s", msg)
		}

		// 5. JSON bodies keep DefaultBinder decoding, and POST does not auto-bind query
		// parameters (method selection is unchanged).
		je := newNestedEcho()
		var jgot nShipment
		je.POST("/json/:region", func(ec *echo.Context) error { return ec.Bind(&jgot) })
		jreq := httptest.NewRequest(http.MethodPost,
			"/json/south?recipients[0].quantity=99",
			strings.NewReader(`{"Recipients":[{"Quantity":6,"Address":{"Zip":"303"}}]}`))
		jreq.Header.Set("Content-Type", echo.MIMEApplicationJSON)
		jw := httptest.NewRecorder()
		je.ServeHTTP(jw, jreq)
		c.Check(jw.Code == http.StatusOK, "json status=%d body=%s", jw.Code, jw.Body.String())
		c.Check(jgot.Region == "south", "json path param=%q", jgot.Region)
		c.Check(len(jgot.Recipients) == 1 && jgot.Recipients[0].Quantity == 6 &&
			jgot.Recipients[0].Address.Zip == "303", "json body decoded=%+v", jgot.Recipients)
		c.Check(jgot.Recipients[0].Quantity != 99, "query must not bind on POST; quantity=%d", jgot.Recipients[0].Quantity)

		// 6. Unsupported media types are rejected with 415 exactly like DefaultBinder.
		ue := newNestedEcho()
		ue.POST("/u", func(ec *echo.Context) error { return ec.Bind(&nShipment{}) })
		ureq := httptest.NewRequest(http.MethodPost, "/u", strings.NewReader("plain"))
		ureq.Header.Set("Content-Type", "text/plain")
		uw := httptest.NewRecorder()
		ue.ServeHTTP(uw, ureq)
		c.Check(uw.Code == http.StatusUnsupportedMediaType, "unsupported media type status=%d", uw.Code)
	})
}

func cloneFileMap(src map[string][]*multipart.FileHeader) map[string][]*multipart.FileHeader {
	dst := make(map[string][]*multipart.FileHeader, len(src))
	for k, v := range src {
		dst[k] = append(dst[k], v...)
	}
	return dst
}
