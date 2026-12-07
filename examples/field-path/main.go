// Command field-path shows how one validation configuration built with
// validation.FieldPath can be reused for different root instances, including
// repeated or concurrent requests, without binding rules to a concrete field
// pointer.
//
// It validates two different forms with the same FieldPath rules and prints
// the nested error tree for the invalid dataset before reporting
// FIELD_PATH_EXAMPLE_OK.
package main

import (
	"context"
	"errors"
	"fmt"

	v "github.com/go-ozzo/ozzo-validation/v4"
)

// row is one repeated form line. The selector uses the Go field name
// "Email"; error paths and FieldLocation.Path use the json tag "email".
type row struct {
	Email string `json:"email"`
	Limit int    `json:"limit"`
	Must  bool   `json:"must"`
}

// form is the root payload: a repeated slice of rows and a map whose keys may
// contain dots.
type form struct {
	Rows   []row           `json:"rows"`
	ByCode map[string]row  `json:"by_code"`
}

func main() {
	// emailRules is shared by every row of every form validated below.
	// The context rule reads the current row through FieldLocation instead of
	// closing over a particular parent instance. It runs before Length so a
	// required-but-empty row gets the row-specific message.
	emailRules := v.FieldPath("Rows[*].Email",
		v.WithContext(func(ctx context.Context, value interface{}) error {
			loc, ok := v.LocationFromContext(ctx)
			if !ok {
				return errors.New("field location is unavailable")
			}
			current, ok := loc.Parent.(row)
			if !ok {
				return fmt.Errorf("unexpected parent type %T", loc.Parent)
			}
			if current.Must && value.(string) == "" {
				return errors.New("email is required for this row")
			}
			return nil
		}),
		v.Length(3, 100),
	)

	// A JSON double-quoted bracket key keeps "a.b" as one map key even though
	// it contains a dot; the error tree nests it as by_code -> "a.b" -> limit.
	limitRules := v.FieldPath(`ByCode["a.b"].Limit`,
		v.Required,
		v.Min(1),
	)

	config := []*v.FieldRules{emailRules, limitRules}

	// Dataset one: two rows, the second of which is a mandatory empty email,
	// plus a map entry with a zero limit.
	first := form{
		Rows: []row{
			{Email: "alice@example.com", Must: true},
			{Email: "", Must: true},
		},
		ByCode: map[string]row{
			"a.b": {Limit: 0},
		},
	}

	fmt.Println("dataset 1:")
	if err := v.ValidateStructWithContext(context.Background(), &first, config...); err != nil {
		if internal, ok := err.(v.InternalError); ok {
			fmt.Println("  internal error:", internal.InternalError())
			return
		}
		fmt.Println("  validation errors:", err)
	} else {
		fmt.Println("  valid")
	}

	// Dataset two: different data, same configuration.
	second := form{
		Rows: []row{
			{Email: "bob@example.com", Must: false},
		},
		ByCode: map[string]row{
			"a.b": {Limit: 5},
		},
	}

	fmt.Println("dataset 2:")
	if err := v.ValidateStructWithContext(context.Background(), &second, config...); err != nil {
		fmt.Println("  validation errors:", err)
		return
	}
	fmt.Println("  valid")

	fmt.Println("FIELD_PATH_EXAMPLE_OK")
}
