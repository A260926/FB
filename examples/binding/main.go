// Command binding demonstrates one shared tenant parameter used both in an
// outer query and in a subquery.
package main

import (
	"fmt"
	"reflect"

	sq "github.com/Masterminds/squirrel"
)

func main() {
	tenant := sq.BindOnce("acme")

	subquery := sq.Select("id").
		From("items").
		Where(sq.Eq{"tenant": tenant})

	query := sq.Select("id").
		From("orders").
		Where(sq.Eq{"tenant": tenant}).
		Where(sq.Expr("item_id IN (?)", subquery)).
		PlaceholderFormat(sq.Dollar)

	sql, args, err := query.ToSql()
	if err != nil {
		panic(err)
	}

	wantSQL := "SELECT id FROM orders WHERE tenant = $1 AND item_id IN (SELECT id FROM items WHERE tenant = $1)"
	if sql != wantSQL {
		panic(fmt.Sprintf("unexpected SQL: %s", sql))
	}
	if !reflect.DeepEqual(args, []interface{}{"acme"}) {
		panic(fmt.Sprintf("unexpected args: %#v", args))
	}

	fmt.Println("BINDING_EXAMPLE_OK")
}
