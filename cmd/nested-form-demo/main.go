// Command nested-form-demo exercises echo.NestedBinder against a real Echo route using
// an in-memory httptest server. It prints the partially bound result and the ordered
// field errors for a multipart upload, then a fully successful URL-encoded form. Any
// behavior assertion failure exits non-zero.
package main

import (
	"bytes"
	"errors"
	"fmt"
	"io"
	"mime/multipart"
	"net/http"
	"net/http/httptest"
	"net/url"
	"os"
	"strings"

	"github.com/labstack/echo/v5"
)

type demoAddress struct {
	Zip string `form:"zip" query:"zip"`
}

type demoRecipient struct {
	Address    demoAddress           `form:"address" query:"address"`
	Quantity   int                   `form:"quantity" query:"quantity"`
	Attachment *multipart.FileHeader `form:"attachment"`
}

type demoShipment struct {
	Recipients []demoRecipient `form:"recipients" query:"recipients"`
}

func main() {
	failed := false
	failf := func(format string, args ...any) {
		failed = true
		fmt.Printf("ASSERT FAIL: "+format+"\n", args...)
	}

	e := echo.New()
	e.Binder = &echo.NestedBinder{}

	// --- Request 1: multipart upload mixing a valid recipient, a real attachment and
	// a failing leaf in another recipient. -------------------------------------------
	var body bytes.Buffer
	mw := multipart.NewWriter(&body)
	writeField := func(k, v string) {
		if err := mw.WriteField(k, v); err != nil {
			panic(err)
		}
	}
	writeField("recipients[0].address.zip", "104")
	writeField("recipients[0].quantity", "3")
	writeField("recipients[2].quantity", "bad") // conversion error, index 2 must not grow the slice
	part, err := mw.CreateFormFile("recipients[0].attachment", "note.txt")
	if err != nil {
		panic(err)
	}
	if _, err := io.WriteString(part, "parcel note\n"); err != nil {
		panic(err)
	}
	if err := mw.Close(); err != nil {
		panic(err)
	}

	var partial demoShipment
	var bindErr error
	e.POST("/upload", func(c *echo.Context) error {
		bindErr = c.Bind(&partial)
		return bindErr
	})
	req := httptest.NewRequest(http.MethodPost, "/upload", &body)
	req.Header.Set("Content-Type", mw.FormDataContentType())
	rec := httptest.NewRecorder()
	e.ServeHTTP(rec, req)

	fmt.Println("== multipart upload with one failing leaf ==")
	fmt.Printf("http_status=%d\n", rec.Code)
	fmt.Printf("bound_recipients=%d\n", len(partial.Recipients))
	for i, r := range partial.Recipients {
		filename := ""
		if r.Attachment != nil {
			filename = r.Attachment.Filename
		}
		fmt.Printf("  recipients[%d]: zip=%q quantity=%d attachment=%q\n", i, r.Address.Zip, r.Quantity, filename)
	}

	var agg *echo.NestedBindingErrors
	if !errors.As(bindErr, &agg) {
		failf("expected *echo.NestedBindingErrors, got %v", bindErr)
	} else {
		fmt.Printf("error_source=%s field_errors=%d\n", agg.Source, len(agg.Fields))
		for _, fe := range agg.Fields {
			fmt.Printf("  - source=%s key=%q field_path=%q cause=%q message=%q\n",
				fe.Source, fe.Key, fe.FieldPath, causeString(fe.Err), fe.Error())
		}
		if len(agg.Fields) != 1 {
			failf("expected exactly 1 field error, got %d", len(agg.Fields))
		} else {
			fe := agg.Fields[0]
			if fe.Source != "form" || fe.Key != "recipients[2].quantity" ||
				fe.FieldPath != "Recipients[2].Quantity" {
				failf("unexpected field error: %+v", fe)
			}
			if strings.Contains(fe.Error(), "bad") {
				failf("field error text must not contain the input value: %q", fe.Error())
			}
		}
	}
	if rec.Code != http.StatusBadRequest {
		failf("expected HTTP 400, got %d", rec.Code)
	}
	if len(partial.Recipients) != 1 {
		failf("failing index must not grow the slice, got %d recipients", len(partial.Recipients))
	} else {
		r := partial.Recipients[0]
		if r.Address.Zip != "104" || r.Quantity != 3 {
			failf("valid sibling not retained: %+v", r)
		}
		if r.Attachment == nil || r.Attachment.Filename != "note.txt" {
			failf("attachment not bound into the same recipient: %+v", r.Attachment)
		} else {
			f, oerr := r.Attachment.Open()
			if oerr != nil {
				failf("cannot open attachment: %v", oerr)
			} else {
				data, rerr := io.ReadAll(f)
				_ = f.Close()
				if rerr != nil || string(data) != "parcel note\n" {
					failf("attachment content mismatch data=%q err=%v", data, rerr)
				}
			}
		}
	}

	// --- Request 2: a fully valid URL-encoded form with sparse slots. ----------------
	form := url.Values{
		"recipients[2].address.zip": {"208"},
		"recipients[2].quantity":    {"7"},
		"recipients[0].quantity":    {"1"},
	}
	var ok2 demoShipment
	e.POST("/encoded", func(c *echo.Context) error { return c.Bind(&ok2) })
	req2 := httptest.NewRequest(http.MethodPost, "/encoded", strings.NewReader(form.Encode()))
	req2.Header.Set("Content-Type", echo.MIMEApplicationForm)
	rec2 := httptest.NewRecorder()
	e.ServeHTTP(rec2, req2)

	fmt.Println("\n== valid url-encoded form ==")
	fmt.Printf("http_status=%d bound_recipients=%d\n", rec2.Code, len(ok2.Recipients))
	for i, r := range ok2.Recipients {
		fmt.Printf("  recipients[%d]: zip=%q quantity=%d\n", i, r.Address.Zip, r.Quantity)
	}
	if rec2.Code != http.StatusOK {
		failf("expected HTTP 200 for valid form, got %d body=%s", rec2.Code, rec2.Body.String())
	}
	if len(ok2.Recipients) != 3 || ok2.Recipients[2].Address.Zip != "208" ||
		ok2.Recipients[2].Quantity != 7 || ok2.Recipients[0].Quantity != 1 ||
		ok2.Recipients[1].Quantity != 0 {
		failf("unexpected bound result: %+v", ok2.Recipients)
	}

	if failed {
		fmt.Println("\nNESTED_FORM_DEMO_FAILED")
		os.Exit(1)
	}
	fmt.Println("\nNESTED_FORM_DEMO_OK")
}

func causeString(err error) string {
	if err == nil {
		return ""
	}
	return err.Error()
}
