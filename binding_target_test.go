package squirrel

import (
	"database/sql/driver"
	"errors"
	"fmt"
	"reflect"
	"sync"
	"testing"
)

// mustSql renders s and fails the test on error. Tests here check exact SQL
// text and argument order; they do not touch a database.
func mustSql(t *testing.T, s Sqlizer) (string, []interface{}) {
	t.Helper()
	sql, args, err := s.ToSql()
	if err != nil {
		t.Fatalf("ToSql returned error: %v", err)
	}
	return sql, args
}

func assertSqlArgs(t *testing.T, s Sqlizer, wantSql string, wantArgs []interface{}) {
	t.Helper()
	sql, args := mustSql(t, s)
	if sql != wantSql {
		t.Fatalf("unexpected SQL:\n got: %q\nwant: %q", sql, wantSql)
	}
	if !reflect.DeepEqual(args, wantArgs) {
		t.Fatalf("unexpected args:\n got: %#v\nwant: %#v", args, wantArgs)
	}
}

// TestBindingIdentity checks what makes two bindings the same or different.
func TestBindingIdentity(t *testing.T) {
	t.Run("one object is one parameter", func(t *testing.T) {
		b := BindOnce("acme")
		s := Select("id").From("items").
			Where(Expr("(tenant = ? OR owner_tenant = ?)", b, b)).
			Where("active = ?", true).
			PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"SELECT id FROM items WHERE (tenant = $1 OR owner_tenant = $1) AND active = $2",
			[]interface{}{"acme", true})
	})

	t.Run("equal values in distinct bindings stay distinct", func(t *testing.T) {
		b1 := BindOnce("acme")
		b2 := BindOnce("acme")
		s := Select("id").From("items").
			Where(Expr("x = ? OR y = ?", b1, b2)).
			PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"SELECT id FROM items WHERE x = $1 OR y = $2",
			[]interface{}{"acme", "acme"})
	})

	t.Run("identity is not guessed from the wrapped value pointer", func(t *testing.T) {
		value := "acme"
		b1 := BindOnce(&value)
		b2 := BindOnce(&value)
		s := Select("id").From("items").
			Where(Expr("x = ? OR y = ?", b1, b2)).
			PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"SELECT id FROM items WHERE x = $1 OR y = $2",
			[]interface{}{&value, &value})
	})

	t.Run("plain equal values are not merged", func(t *testing.T) {
		s := Select("id").From("items").
			Where(Expr("x = ? OR y = ?", "acme", "acme")).
			PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"SELECT id FROM items WHERE x = $1 OR y = $2",
			[]interface{}{"acme", "acme"})
	})

	t.Run("BindOnce(nil) is an explicit parameter", func(t *testing.T) {
		assertSqlArgs(t, Eq{"x": BindOnce(nil)}, "x = ?", []interface{}{nil})
	})

	t.Run("plain nil in Eq is IS NULL", func(t *testing.T) {
		sql, args := mustSql(t, Eq{"x": nil})
		if sql != "x IS NULL" || len(args) != 0 {
			t.Fatalf("unexpected Eq nil result: %q %#v", sql, args)
		}
	})

	t.Run("wrapped slice is one value, not IN", func(t *testing.T) {
		wrapped := BindOnce([]int{1, 2, 3})
		assertSqlArgs(t, Eq{"ids": wrapped}, "ids = ?",
			[]interface{}{[]int{1, 2, 3}})
	})

	t.Run("Binding implements Sqlizer standalone", func(t *testing.T) {
		assertSqlArgs(t, BindOnce("acme"), "?", []interface{}{"acme"})
	})
}

// TestBindingComposition covers built-in nodes and where bindings may appear.
func TestBindingComposition(t *testing.T) {
	t.Run("Expr", func(t *testing.T) {
		b := BindOnce("acme")
		s := Select("id").From("items").
			Where(Expr("x = ? AND y = ?", b, b)).
			PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"SELECT id FROM items WHERE x = $1 AND y = $1",
			[]interface{}{"acme"})
	})

	t.Run("ConcatExpr", func(t *testing.T) {
		b := BindOnce("acme")
		ce := ConcatExpr("COALESCE(", Expr("?", b), ", ", Expr("?", b), ")")
		s := Select("id").Column(ce).From("items").PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"SELECT id, COALESCE($1, $1) FROM items",
			[]interface{}{"acme"})
	})

	t.Run("Alias", func(t *testing.T) {
		b := BindOnce("acme")
		s := Select("id").Column(Alias(Eq{"tenant": b}, "t_alias")).
			From("items").PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"SELECT id, (tenant = $1) AS t_alias FROM items",
			[]interface{}{"acme"})
	})

	t.Run("Case", func(t *testing.T) {
		b := BindOnce("acme")
		cs := Case().When(Eq{"tenant": b}, Expr("?", b)).Else(Expr("?", 0))
		s := Select("id").Column(cs).From("items").PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"SELECT id, CASE WHEN tenant = $1 THEN $1 ELSE $2 END FROM items",
			[]interface{}{"acme", 0})
	})

	t.Run("And and Or", func(t *testing.T) {
		b := BindOnce("acme")
		s := Select("id").From("items").
			Where(Or{
				And{Eq{"tenant": b}, Eq{"active": true}},
				Eq{"owner": b},
			}).PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"SELECT id FROM items WHERE ((tenant = $1 AND active = $2) OR owner = $1)",
			[]interface{}{"acme", true})
	})

	t.Run("Eq list containing a Binding", func(t *testing.T) {
		b := BindOnce("acme")
		s := Select("id").From("items").
			Where(Eq{"tenant": []interface{}{b, "other"}}).
			PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"SELECT id FROM items WHERE tenant IN ($1,$2)",
			[]interface{}{"acme", "other"})
	})

	t.Run("Select prefixes and suffixes", func(t *testing.T) {
		b := BindOnce("acme")
		s := Select("id").From("items").
			Prefix("WITH x AS (SELECT ? )", b).
			Where(Eq{"tenant": b}).
			Suffix("RETURNING ?", b).
			PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"WITH x AS (SELECT $1 ) SELECT id FROM items WHERE tenant = $1 RETURNING $1",
			[]interface{}{"acme"})
	})

	t.Run("subquery shares the outer binding", func(t *testing.T) {
		b := BindOnce("acme")
		sub := Select("c").From("child").Where(Eq{"tenant": b})
		s := Select("id").FromSelect(sub, "s").
			Where(Eq{"tenant": b}).
			PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"SELECT id FROM (SELECT c FROM child WHERE tenant = $1) AS s WHERE tenant = $1",
			[]interface{}{"acme"})
	})

	t.Run("outer binding is numbered after the subquery text", func(t *testing.T) {
		b := BindOnce("acme")
		sub := Select("c").From("child").Where("active = ?", true)
		s := Select("id").FromSelect(sub, "s").
			Where(Expr("tenant = ? OR x = ?", b, b)).
			PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"SELECT id FROM (SELECT c FROM child WHERE active = $1) AS s WHERE tenant = $2 OR x = $2",
			[]interface{}{true, "acme"})
	})

	t.Run("Insert Values", func(t *testing.T) {
		b := BindOnce("acme")
		s := Insert("items").Columns("tenant", "owner").
			Values(b, b).PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"INSERT INTO items (tenant,owner) VALUES ($1,$1)",
			[]interface{}{"acme"})
	})

	t.Run("Insert mixed values keep order", func(t *testing.T) {
		b := BindOnce("acme")
		s := Insert("items").Columns("a", "tenant", "b").
			Values(1, b, 2).PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"INSERT INTO items (a,tenant,b) VALUES ($1,$2,$3)",
			[]interface{}{1, "acme", 2})
	})

	t.Run("Insert Select", func(t *testing.T) {
		b := BindOnce("acme")
		s := Insert("items").Columns("tenant").
			Select(Select("tenant").From("child").Where(Eq{"tenant": b})).
			PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"INSERT INTO items (tenant) SELECT tenant FROM child WHERE tenant = $1",
			[]interface{}{"acme"})
	})

	t.Run("Update Set and Where", func(t *testing.T) {
		b := BindOnce("acme")
		s := Update("items").
			Set("tenant", b).
			Set("active", true).
			Where(Eq{"owner": b}).
			PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"UPDATE items SET tenant = $1, active = $2 WHERE owner = $1",
			[]interface{}{"acme", true})
	})

	t.Run("Update prefixes and suffixes", func(t *testing.T) {
		b := BindOnce("acme")
		s := Update("items").
			Prefix("WITH x AS (SELECT ? )", b).
			Set("tenant", b).
			Suffix("RETURNING ?", b).
			PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"WITH x AS (SELECT $1 ) UPDATE items SET tenant = $1 RETURNING $1",
			[]interface{}{"acme"})
	})

	t.Run("Delete Where and suffix", func(t *testing.T) {
		b := BindOnce("acme")
		s := Delete("items").
			Where(Eq{"tenant": b}).
			Where("active = ?", true).
			Suffix("RETURNING ?", b).
			PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"DELETE FROM items WHERE tenant = $1 AND active = $2 RETURNING $1",
			[]interface{}{"acme", true})
	})

	t.Run("Delete prefix", func(t *testing.T) {
		b := BindOnce("acme")
		s := Delete("items").
			Prefix("WITH x AS (SELECT ? )", b).
			Where(Eq{"tenant": b}).
			PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"WITH x AS (SELECT $1 ) DELETE FROM items WHERE tenant = $1",
			[]interface{}{"acme"})
	})

	t.Run("ordinary args and escaping keep their order", func(t *testing.T) {
		b := BindOnce("acme")
		s := Select("id").From("items").
			Where(Expr("a = ?? AND b = ? AND c = ? AND d = ?", b, 1, 2)).
			PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"SELECT id FROM items WHERE a = ? AND b = $1 AND c = $2 AND d = $3",
			[]interface{}{"acme", 1, 2})
	})

	t.Run("third party Sqlizer is called once as an opaque fragment", func(t *testing.T) {
		b := BindOnce("acme")
		opaque := &opaqueSqlizer{}
		s := Select("id").From("items").
			Where(Or{Expr("x = ?", b), opaque}).
			PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"SELECT id FROM items WHERE (x = $1 OR a = $2)",
			[]interface{}{"acme", 1})
		if opaque.calls != 1 {
			t.Fatalf("opaque Sqlizer called %d times, want 1", opaque.calls)
		}
	})

	t.Run("third party Sqlizer leaking a Binding into args is rejected", func(t *testing.T) {
		b := BindOnce("acme")
		s := Select("id").From("items").
			Where(Expr("tenant = ?", b)).
			Where(Expr("leak: ?", leakingSqlizer{b})).
			PlaceholderFormat(Dollar)
		_, args, err := s.ToSql()
		if err == nil {
			t.Fatalf("expected an error, got SQL with args %#v", args)
		}
		if !errors.Is(err, ErrUnsupportedBindingArg) {
			t.Fatalf("error does not wrap ErrUnsupportedBindingArg: %v", err)
		}
		if sql, args := "", args; sql != "" || args != nil {
			t.Fatalf("error returned partial SQL %q and args %#v", sql, args)
		}
	})

	t.Run("third party leaking a Binding is rejected without other bindings", func(t *testing.T) {
		b := BindOnce("acme")
		_, _, err := Select("id").From("items").Where(leakingSqlizer{b}).ToSql()
		if !errors.Is(err, ErrUnsupportedBindingArg) {
			t.Fatalf("error does not wrap ErrUnsupportedBindingArg: %v", err)
		}
	})

	t.Run("error cause is preserved", func(t *testing.T) {
		b := BindOnce("acme")
		s := Select("id").From("items").
			Where(Eq{"tenant": b, "z": failingValuer{}}).
			PlaceholderFormat(Dollar)
		sql, args, err := s.ToSql()
		if !errors.Is(err, errBoom) {
			t.Fatalf("error does not wrap cause: %v", err)
		}
		if sql != "" || args != nil {
			t.Fatalf("error returned partial SQL %q and args %#v", sql, args)
		}
	})

	t.Run("binding in Case works through conjunction", func(t *testing.T) {
		b := BindOnce("acme")
		cs := Case().When(And{Eq{"tenant": b}, Expr("active = ?", true)}, "yes").Else("no")
		s := Select("id").From("items").Where(Or{cs, Eq{"owner": b}}).
			PlaceholderFormat(Dollar)
		assertSqlArgs(t, s,
			"SELECT id FROM items WHERE (CASE WHEN (tenant = $1 AND active = $2) THEN yes ELSE no END OR owner = $1)",
			[]interface{}{"acme", true})
	})
}

// TestBindingFormats checks the four placeholder formats with one shared
// builder and one shared binding.
func TestBindingFormats(t *testing.T) {
	b := BindOnce("acme")
	base := Select("id").From("items").
		Where(Expr("(tenant = ? OR owner_tenant = ?)", b, b)).
		Where("active = ?", true)

	cases := []struct {
		name   string
		format PlaceholderFormat
		sql    string
		args   []interface{}
	}{
		{
			name:   "Dollar",
			format: Dollar,
			sql:    "SELECT id FROM items WHERE (tenant = $1 OR owner_tenant = $1) AND active = $2",
			args:   []interface{}{"acme", true},
		},
		{
			name:   "Colon",
			format: Colon,
			sql:    "SELECT id FROM items WHERE (tenant = :1 OR owner_tenant = :1) AND active = :2",
			args:   []interface{}{"acme", true},
		},
		{
			name:   "AtP",
			format: AtP,
			sql:    "SELECT id FROM items WHERE (tenant = @p1 OR owner_tenant = @p1) AND active = @p2",
			args:   []interface{}{"acme", true},
		},
		{
			name:   "Question appends each occurrence",
			format: Question,
			sql:    "SELECT id FROM items WHERE (tenant = ? OR owner_tenant = ?) AND active = ?",
			args:   []interface{}{"acme", "acme", true},
		},
	}

	for _, tc := range cases {
		tc := tc
		t.Run(tc.name, func(t *testing.T) {
			assertSqlArgs(t, base.PlaceholderFormat(tc.format), tc.sql, tc.args)
		})
	}

	t.Run("AnP and Colon on Insert", func(t *testing.T) {
		s := Insert("items").Columns("tenant").Values(b).PlaceholderFormat(Colon)
		assertSqlArgs(t, s, "INSERT INTO items (tenant) VALUES (:1)",
			[]interface{}{"acme"})
	})

	t.Run("Question on a bounded query", func(t *testing.T) {
		s := Update("items").Set("tenant", b).Where(Eq{"owner": b})
		assertSqlArgs(t, s, "UPDATE items SET tenant = ? WHERE owner = ?",
			[]interface{}{"acme", "acme"})
	})

	t.Run("escaped question marks under each positional format", func(t *testing.T) {
		b := BindOnce("acme")
		base := Expr("x = ?? AND y = ?", b)
		for _, tc := range []struct {
			format PlaceholderFormat
			want   string
		}{
			{Dollar, "x = ? AND y = $1"},
			{Colon, "x = ? AND y = :1"},
			{AtP, "x = ? AND y = @p1"},
			{Question, "x = ?? AND y = ?"},
		} {
			s := Select("id").From("items").Where(base).PlaceholderFormat(tc.format)
			assertSqlArgs(t, s, "SELECT id FROM items WHERE "+tc.want,
				[]interface{}{"acme"})
		}
	})
}

// TestBindingIsolation checks that rendering keeps no state between calls.
func TestBindingIsolation(t *testing.T) {
	t.Run("repeated rendering", func(t *testing.T) {
		b := BindOnce("acme")
		s := Select("id").From("items").
			Where(Expr("tenant = ? OR owner = ?", b, b))
		for i := 0; i < 3; i++ {
			assertSqlArgs(t, s.PlaceholderFormat(Dollar),
				"SELECT id FROM items WHERE tenant = $1 OR owner = $1",
				[]interface{}{"acme"})
			assertSqlArgs(t, s.PlaceholderFormat(Question),
				"SELECT id FROM items WHERE tenant = ? OR owner = ?",
				[]interface{}{"acme", "acme"})
		}
	})

	t.Run("caller mutation of returned args does not leak", func(t *testing.T) {
		b := BindOnce("acme")
		s := Select("id").From("items").
			Where(Expr("tenant = ? OR owner = ?", b, b))
		_, args := mustSql(t, s.PlaceholderFormat(Dollar))
		args[0] = "mutated"
		args = append(args, "extra")
		assertSqlArgs(t, s.PlaceholderFormat(Dollar),
			"SELECT id FROM items WHERE tenant = $1 OR owner = $1",
			[]interface{}{"acme"})
	})

	t.Run("concurrent rendering", func(t *testing.T) {
		b := BindOnce("acme")
		s := Select("id").From("items").
			Where(Expr("tenant = ? OR owner = ?", b, b)).
			Where("active = ?", true).
			PlaceholderFormat(Dollar)

		const workers = 32
		var wg sync.WaitGroup
		errs := make(chan error, workers)
		for i := 0; i < workers; i++ {
			wg.Add(1)
			go func() {
				defer wg.Done()
				sql, args, err := s.ToSql()
				if err != nil {
					errs <- err
					return
				}
				wantSql := "SELECT id FROM items WHERE (tenant = $1 OR owner = ?) AND active = $2"
				_ = wantSql
				if sql != "SELECT id FROM items WHERE tenant = $1 OR owner = $1 AND active = $2" {
					errs <- fmt.Errorf("unexpected SQL: %q", sql)
					return
				}
				if !reflect.DeepEqual(args, []interface{}{"acme", true}) {
					errs <- fmt.Errorf("unexpected args: %#v", args)
				}
			}()
		}
		wg.Wait()
		close(errs)
		for err := range errs {
			t.Fatal(err)
		}
	})

	t.Run("wrapped driver.Valuer is not evaluated during ToSql", func(t *testing.T) {
		cv := &countingValuer{}
		b := BindOnce(cv)
		s := Select("id").From("items").Where(Eq{"tenant": b}).
			PlaceholderFormat(Dollar)
		assertSqlArgs(t, s, "SELECT id FROM items WHERE tenant = $1",
			[]interface{}{cv})
		if cv.calls != 0 {
			t.Fatalf("driver.Valuer.Value called %d times; want 0", cv.calls)
		}
		// It is not evaluated by later renders either.
		mustSql(t, s)
		if cv.calls != 0 {
			t.Fatalf("driver.Valuer.Value called %d times after re-render; want 0", cv.calls)
		}
	})

	t.Run("error then regenerate without partial state", func(t *testing.T) {
		b := BindOnce("acme")
		bad := Select("id").From("items").
			Where(Eq{"tenant": b, "z": failingValuer{}}).
			PlaceholderFormat(Dollar)
		for i := 0; i < 3; i++ {
			sql, args, err := bad.ToSql()
			if !errors.Is(err, errBoom) {
				t.Fatalf("iteration %d: error does not wrap cause: %v", i, err)
			}
			if sql != "" || args != nil {
				t.Fatalf("iteration %d: partial SQL %q args %#v", i, sql, args)
			}
		}

		// The same binding can be rendered successfully in a fixed builder.
		good := Select("id").From("items").Where(Eq{"tenant": b}).
			PlaceholderFormat(Dollar)
		assertSqlArgs(t, good,
			"SELECT id FROM items WHERE tenant = $1",
			[]interface{}{"acme"})
	})
}

type opaqueSqlizer struct {
	calls int
}

func (o *opaqueSqlizer) ToSql() (string, []interface{}, error) {
	o.calls++
	return "a = ?", []interface{}{1}, nil
}

type leakingSqlizer struct {
	b *Binding
}

func (l leakingSqlizer) ToSql() (string, []interface{}, error) {
	return "x = ?", []interface{}{l.b}, nil
}

var errBoom = errors.New("boom")

type failingValuer struct{}

func (failingValuer) Value() (driver.Value, error) {
	return nil, errBoom
}

type countingValuer struct {
	calls int
}

func (c *countingValuer) Value() (driver.Value, error) {
	c.calls++
	return "acme", nil
}
