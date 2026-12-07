package squirrel

import (
	"bytes"
	"database/sql/driver"
	"errors"
	"fmt"
	"reflect"
	"strings"

	"github.com/lann/builder"
)

// Binding is an explicitly shared SQL parameter. A single *Binding value
// represents one logical parameter no matter how many times it appears in a
// query. Two distinct bindings remain distinct parameters even if their values
// are equal.
//
// A Binding stores the value it was created with and does not copy it or call
// its driver.Valuer.Value method while building SQL. Callers must not modify
// the wrapped value concurrently with ToSql.
type Binding struct {
	value interface{}
}

// BindOnce creates a Binding for value.
//
// The returned *Binding implements Sqlizer and can be used anywhere a value is
// accepted, including Expr arguments, Eq values and lists, Insert.Values and
// Update.Set. BindOnce(nil) is an explicit parameter and is different from an
// unwrapped nil in Eq, which produces IS NULL. A slice wrapped by BindOnce is
// treated as a single value rather than expanded into an IN list.
func BindOnce(value interface{}) *Binding {
	return &Binding{value: value}
}

// ToSql implements Sqlizer. A Binding rendered on its own contributes a single
// parameter.
func (b *Binding) ToSql() (string, []interface{}, error) {
	if b == nil {
		return "", nil, errors.New("squirrel: nil *Binding")
	}
	return "?", []interface{}{b.value}, nil
}

func (b *Binding) toSqlRaw() (string, []interface{}, error) {
	return b.ToSql()
}

// ErrUnsupportedBindingArg is returned when a third-party Sqlizer puts a
// *Binding into its returned args slice. Such a value cannot be passed to a
// database driver; BindOnce must be used with squirrel's built-in nodes so that
// its identity is preserved until the outermost ToSql call.
var ErrUnsupportedBindingArg = errors.New(
	"squirrel: a Sqlizer returned a *Binding in its args; " +
		"BindOnce must be used with built-in squirrel builders")

// validateBindingArgs guards the pre-existing rendering path. Built-in nodes
// never put a *Binding in args, so finding one there means an opaque
// third-party Sqlizer did. Returning it to a driver is never safe.
func validateBindingArgs(sql string, args []interface{}, err error) (string, []interface{}, error) {
	if err != nil {
		return sql, args, err
	}
	for _, arg := range args {
		if _, ok := arg.(*Binding); ok {
			return "", nil, ErrUnsupportedBindingArg
		}
	}
	return sql, args, nil
}

// renderContext holds the state for one top-level Sqlizer rendering. It is
// never shared between ToSql calls.
type renderContext struct {
	positional bool
	prefix     string
	next       int
	positions  map[*Binding]int
	args       []interface{}
}

func newRenderContext(format PlaceholderFormat) (*renderContext, error) {
	ctx := &renderContext{positions: make(map[*Binding]int)}
	switch format.(type) {
	case nil, questionFormat:
		// Question placeholders have no reusable number. Every occurrence
		// contributes its own args entry and the SQL text is left with "?".
	case dollarFormat:
		ctx.positional = true
		ctx.prefix = "$"
	case colonFormat:
		ctx.positional = true
		ctx.prefix = ":"
	case atpFormat:
		ctx.positional = true
		ctx.prefix = "@p"
	default:
		return nil, fmt.Errorf(
			"squirrel: PlaceholderFormat %T cannot be used with BindOnce", format)
	}
	return ctx, nil
}

func (r *renderContext) placeholder(position int) string {
	return fmt.Sprintf("%s%d", r.prefix, position)
}

func (r *renderContext) emitBinding(b *Binding) string {
	if !r.positional {
		r.args = append(r.args, b.value)
		return "?"
	}
	if position, ok := r.positions[b]; ok {
		return r.placeholder(position)
	}
	r.next++
	r.positions[b] = r.next
	r.args = append(r.args, b.value)
	return r.placeholder(r.next)
}

func (r *renderContext) emitPlain(value interface{}) string {
	if !r.positional {
		r.args = append(r.args, value)
		return "?"
	}
	r.next++
	r.args = append(r.args, value)
	return r.placeholder(r.next)
}

// escapedQuestion returns the SQL text produced for an escaped "??". Only the
// positional formats unescape it; Question leaves it untouched, matching the
// existing placeholder replacement behavior.
func (r *renderContext) escapedQuestion() string {
	if r.positional {
		return "?"
	}
	return "??"
}

// renderFragment renders a plain SQL fragment containing "?" placeholders and
// its corresponding args. Binding args keep their identity.
func (r *renderContext) renderFragment(fragment string, args []interface{}) (string, error) {
	var buf bytes.Buffer
	ai := 0

	for {
		p := strings.Index(fragment, "?")
		if p < 0 {
			buf.WriteString(fragment)
			break
		}
		if len(fragment) > p+1 && fragment[p:p+2] == "??" {
			buf.WriteString(fragment[:p])
			buf.WriteString(r.escapedQuestion())
			fragment = fragment[p+2:]
			continue
		}

		buf.WriteString(fragment[:p])
		if ai < len(args) {
			arg := args[ai]
			ai++
			if b, ok := arg.(*Binding); ok {
				if b == nil {
					return "", errors.New("squirrel: nil *Binding")
				}
				buf.WriteString(r.emitBinding(b))
			} else {
				buf.WriteString(r.emitPlain(arg))
			}
		} else if r.positional {
			// A positional format numbers every placeholder, even one with no
			// corresponding arg, matching ReplacePlaceholders.
			r.next++
			buf.WriteString(r.placeholder(r.next))
		} else {
			buf.WriteString("?")
		}
		fragment = fragment[p+1:]
	}

	for ; ai < len(args); ai++ {
		// Preserve extra args in their original order, as the existing
		// rendering paths do. A binding among them still must not reach the
		// driver as an object, so unwrap it to its value.
		arg := args[ai]
		if b, ok := arg.(*Binding); ok {
			if b == nil {
				return "", errors.New("squirrel: nil *Binding")
			}
			r.args = append(r.args, b.value)
		} else {
			r.args = append(r.args, arg)
		}
	}
	return buf.String(), nil
}

func (r *renderContext) appendParts(parts []Sqlizer, buf *bytes.Buffer, sep string) error {
	// This intentionally mirrors the pre-existing appendToSql separator logic,
	// including how it treats empty parts, so SQL text is unchanged.
	for i, p := range parts {
		partSQL, err := r.renderSqlizer(p)
		if err != nil {
			return err
		}
		if len(partSQL) == 0 {
			continue
		}
		if i > 0 {
			buf.WriteString(sep)
		}
		buf.WriteString(partSQL)
	}
	return nil
}

func (r *renderContext) renderSqlizer(s Sqlizer) (string, error) {
	switch v := s.(type) {
	case nil:
		return "", nil
	case *Binding:
		if v == nil {
			return "", errors.New("squirrel: nil *Binding")
		}
		return r.emitBinding(v), nil

	case part:
		return r.renderPart(v)
	case *part:
		if v == nil {
			return "", nil
		}
		return r.renderPart(*v)

	case wherePart:
		return r.renderWherePart(v)
	case *wherePart:
		if v == nil {
			return "", nil
		}
		return r.renderWherePart(*v)

	case expr:
		return r.renderExpr(v)
	case *expr:
		if v == nil {
			return "", nil
		}
		return r.renderExpr(*v)

	case concatExpr:
		return r.renderConcatExpr(v)

	case aliasExpr:
		return r.renderAliasExpr(v)

	case Eq:
		return r.renderEq(map[string]interface{}(v), false)
	case NotEq:
		return r.renderEq(map[string]interface{}(v), true)

	case Like:
		return r.renderLike(map[string]interface{}(v), "LIKE")
	case NotLike:
		return r.renderLike(map[string]interface{}(v), "NOT LIKE")
	case ILike:
		return r.renderLike(map[string]interface{}(v), "ILIKE")
	case NotILike:
		return r.renderLike(map[string]interface{}(v), "NOT ILIKE")

	case Lt:
		return r.renderLt(map[string]interface{}(v), "<", false)
	case LtOrEq:
		return r.renderLt(map[string]interface{}(v), "<", true)
	case Gt:
		return r.renderLt(map[string]interface{}(v), ">", false)
	case GtOrEq:
		return r.renderLt(map[string]interface{}(v), ">", true)

	case And:
		return r.renderConjunction(conj(v), " AND ", sqlTrue)
	case Or:
		return r.renderConjunction(conj(v), " OR ", sqlFalse)

	case CaseBuilder:
		data := builder.GetStruct(v).(caseData)
		return r.renderCaseData(&data)
	case *caseData:
		return r.renderCaseData(v)

	case SelectBuilder:
		data := builder.GetStruct(v).(selectData)
		return r.renderSelectData(&data)
	case *SelectBuilder:
		if v == nil {
			return "", errors.New("squirrel: nil *SelectBuilder")
		}
		data := builder.GetStruct(*v).(selectData)
		return r.renderSelectData(&data)
	case *selectData:
		return r.renderSelectData(v)

	case InsertBuilder:
		data := builder.GetStruct(v).(insertData)
		return r.renderInsertData(&data)
	case *InsertBuilder:
		if v == nil {
			return "", errors.New("squirrel: nil *InsertBuilder")
		}
		data := builder.GetStruct(*v).(insertData)
		return r.renderInsertData(&data)
	case *insertData:
		return r.renderInsertData(v)

	case UpdateBuilder:
		data := builder.GetStruct(v).(updateData)
		return r.renderUpdateData(&data)
	case *UpdateBuilder:
		if v == nil {
			return "", errors.New("squirrel: nil *UpdateBuilder")
		}
		data := builder.GetStruct(*v).(updateData)
		return r.renderUpdateData(&data)
	case *updateData:
		return r.renderUpdateData(v)

	case DeleteBuilder:
		data := builder.GetStruct(v).(deleteData)
		return r.renderDeleteData(&data)
	case *DeleteBuilder:
		if v == nil {
			return "", errors.New("squirrel: nil *DeleteBuilder")
		}
		data := builder.GetStruct(*v).(deleteData)
		return r.renderDeleteData(&data)
	case *deleteData:
		return r.renderDeleteData(v)

	default:
		// Third-party Sqlizer: treat it as opaque and call it exactly once.
		sql, args, err := s.ToSql()
		if err != nil {
			return "", err
		}
		for _, arg := range args {
			if _, ok := arg.(*Binding); ok {
				return "", fmt.Errorf("%w (from %T)", ErrUnsupportedBindingArg, s)
			}
		}
		return r.renderFragment(sql, args)
	}
}

func (r *renderContext) renderPart(p part) (string, error) {
	switch pred := p.pred.(type) {
	case nil:
		return "", nil
	case string:
		return r.renderFragment(pred, p.args)
	case Sqlizer:
		if b, ok := pred.(*Binding); ok {
			if b == nil {
				return "", errors.New("squirrel: nil *Binding")
			}
			return r.emitBinding(b), nil
		}
		return r.renderSqlizer(pred)
	default:
		return "", fmt.Errorf("expected string or Sqlizer, not %T", pred)
	}
}

func (r *renderContext) renderWherePart(p wherePart) (string, error) {
	switch pred := p.pred.(type) {
	case nil:
		return "", nil
	case map[string]interface{}:
		return r.renderEq(pred, false)
	case string:
		return r.renderFragment(pred, p.args)
	case Sqlizer:
		if b, ok := pred.(*Binding); ok {
			if b == nil {
				return "", errors.New("squirrel: nil *Binding")
			}
			return r.emitBinding(b), nil
		}
		return r.renderSqlizer(pred)
	default:
		return "", fmt.Errorf("expected string-keyed map or string, not %T", pred)
	}
}

func (r *renderContext) renderExpr(e expr) (string, error) {
	var buf bytes.Buffer
	ap := e.args
	sp := e.sql

	for len(ap) > 0 && len(sp) > 0 {
		i := strings.Index(sp, "?")
		if i < 0 {
			break
		}
		if len(sp) > i+1 && sp[i+1:i+2] == "?" {
			buf.WriteString(sp[:i])
			buf.WriteString(r.escapedQuestion())
			sp = sp[i+2:]
			continue
		}

		buf.WriteString(sp[:i])

		arg := ap[0]
		if b, ok := arg.(*Binding); ok {
			if b == nil {
				return "", errors.New("squirrel: nil *Binding")
			}
			buf.WriteString(r.emitBinding(b))
		} else if as, ok := arg.(Sqlizer); ok {
			asSQL, err := r.renderSqlizer(as)
			if err != nil {
				return "", err
			}
			buf.WriteString(asSQL)
		} else {
			buf.WriteString(r.emitPlain(arg))
		}

		ap = ap[1:]
		sp = sp[i+1:]
	}

	buf.WriteString(sp)
	if r.positional {
		sql, err := r.numberRemainingPlaceholders(sp)
		if err != nil {
			return "", err
		}
		buf.Truncate(buf.Len() - len(sp))
		buf.WriteString(sql)
	}
	for _, arg := range ap {
		// Match the existing Expr behavior: leftover arguments are returned
		// unchanged when the SQL fragment has no placeholders for them. A
		// binding is unwrapped so its object never reaches the driver.
		if b, ok := arg.(*Binding); ok {
			if b == nil {
				return "", errors.New("squirrel: nil *Binding")
			}
			r.args = append(r.args, b.value)
		} else {
			r.args = append(r.args, arg)
		}
	}
	return buf.String(), nil
}

// numberRemainingPlaceholders replaces any remaining unescaped "?" in a
// leftover SQL tail with numbered placeholders.
func (r *renderContext) numberRemainingPlaceholders(fragment string) (string, error) {
	var buf bytes.Buffer
	for {
		p := strings.Index(fragment, "?")
		if p < 0 {
			buf.WriteString(fragment)
			return buf.String(), nil
		}
		if len(fragment) > p+1 && fragment[p:p+2] == "??" {
			buf.WriteString(fragment[:p])
			buf.WriteString(r.escapedQuestion())
			fragment = fragment[p+2:]
			continue
		}
		buf.WriteString(fragment[:p])
		r.next++
		buf.WriteString(r.placeholder(r.next))
		fragment = fragment[p+1:]
	}
}

func (r *renderContext) renderConcatExpr(ce concatExpr) (string, error) {
	var buf bytes.Buffer
	for _, part := range ce {
		switch p := part.(type) {
		case string:
			buf.WriteString(p)
		case Sqlizer:
			if b, ok := p.(*Binding); ok {
				if b == nil {
					return "", errors.New("squirrel: nil *Binding")
				}
				buf.WriteString(r.emitBinding(b))
				continue
			}
			sql, err := r.renderSqlizer(p)
			if err != nil {
				return "", err
			}
			buf.WriteString(sql)
		default:
			return "", fmt.Errorf("%#v is not a string or Sqlizer", part)
		}
	}
	return buf.String(), nil
}

func (r *renderContext) renderAliasExpr(e aliasExpr) (string, error) {
	sql, err := r.renderSqlizer(e.expr)
	if err != nil {
		return "", err
	}
	return fmt.Sprintf("(%s) AS %s", sql, e.alias), nil
}

// bindingValue reports whether val is a Binding and returns it. This must be
// checked before driver.Valuer and reflection handling so a binding's identity
// is never lost and its wrapped value is never dereferenced or evaluated.
func bindingValue(val interface{}) (*Binding, bool) {
	if b, ok := val.(*Binding); ok {
		return b, true
	}
	return nil, false
}

func (r *renderContext) emitValueOrBinding(val interface{}) (string, error) {
	if b, ok := bindingValue(val); ok {
		if b == nil {
			return "", errors.New("squirrel: nil *Binding")
		}
		return r.emitBinding(b), nil
	}
	return r.emitPlain(val), nil
}

func (r *renderContext) renderEq(eq map[string]interface{}, useNotOpr bool) (string, error) {
	if len(eq) == 0 {
		return sqlTrue, nil
	}

	equalOpr := "="
	inOpr := "IN"
	nullOpr := "IS"
	inEmptyExpr := sqlFalse
	if useNotOpr {
		equalOpr = "<>"
		inOpr = "NOT IN"
		nullOpr = "IS NOT"
		inEmptyExpr = sqlTrue
	}

	var exprs []string
	for _, key := range getSortedKeys(eq) {
		val := eq[key]

		if b, ok := bindingValue(val); ok {
			if b == nil {
				return "", errors.New("squirrel: nil *Binding")
			}
			exprs = append(exprs, fmt.Sprintf("%s %s %s", key, equalOpr, r.emitBinding(b)))
			continue
		}

		switch v := val.(type) {
		case driver.Valuer:
			var err error
			val, err = v.Value()
			if err != nil {
				return "", err
			}
		}

		rv := reflect.ValueOf(val)
		if rv.Kind() == reflect.Ptr {
			if rv.IsNil() {
				val = nil
			} else {
				val = rv.Elem().Interface()
			}
		}

		if b, ok := bindingValue(val); ok {
			if b == nil {
				return "", errors.New("squirrel: nil *Binding")
			}
			exprs = append(exprs, fmt.Sprintf("%s %s %s", key, equalOpr, r.emitBinding(b)))
			continue
		}

		if val == nil {
			exprs = append(exprs, fmt.Sprintf("%s %s NULL", key, nullOpr))
			continue
		}

		if isListType(val) {
			valVal := reflect.ValueOf(val)
			if valVal.Len() == 0 {
				exprs = append(exprs, inEmptyExpr)
				continue
			}
			placeholders := make([]string, valVal.Len())
			for i := 0; i < valVal.Len(); i++ {
				item := valVal.Index(i).Interface()
				placeholder, err := r.emitValueOrBinding(item)
				if err != nil {
					return "", err
				}
				placeholders[i] = placeholder
			}
			exprs = append(exprs, fmt.Sprintf("%s %s (%s)", key, inOpr, strings.Join(placeholders, ",")))
			continue
		}

		placeholders, err := r.emitValueOrBinding(val)
		if err != nil {
			return "", err
		}
		exprs = append(exprs, fmt.Sprintf("%s %s %s", key, equalOpr, placeholders))
	}

	return strings.Join(exprs, " AND "), nil
}

func (r *renderContext) renderLike(lk map[string]interface{}, opr string) (string, error) {
	var exprs []string
	for key, val := range lk {
		if b, ok := bindingValue(val); ok {
			if b == nil {
				return "", errors.New("squirrel: nil *Binding")
			}
			exprs = append(exprs, fmt.Sprintf("%s %s %s", key, opr, r.emitBinding(b)))
			continue
		}

		switch v := val.(type) {
		case driver.Valuer:
			var err error
			val, err = v.Value()
			if err != nil {
				return "", err
			}
		}

		if val == nil {
			return "", fmt.Errorf("cannot use null with like operators")
		}
		if isListType(val) {
			return "", fmt.Errorf("cannot use array or slice with like operators")
		}
		placeholder, err := r.emitValueOrBinding(val)
		if err != nil {
			return "", err
		}
		exprs = append(exprs, fmt.Sprintf("%s %s %s", key, opr, placeholder))
	}
	return strings.Join(exprs, " AND "), nil
}

func (r *renderContext) renderLt(lt map[string]interface{}, opr string, orEq bool) (string, error) {
	if orEq {
		opr += "="
	}

	var exprs []string
	for _, key := range getSortedKeys(lt) {
		val := lt[key]

		if b, ok := bindingValue(val); ok {
			if b == nil {
				return "", errors.New("squirrel: nil *Binding")
			}
			exprs = append(exprs, fmt.Sprintf("%s %s %s", key, opr, r.emitBinding(b)))
			continue
		}

		switch v := val.(type) {
		case driver.Valuer:
			var err error
			val, err = v.Value()
			if err != nil {
				return "", err
			}
		}

		if val == nil {
			return "", fmt.Errorf("cannot use null with less than or greater than operators")
		}
		if isListType(val) {
			return "", fmt.Errorf("cannot use array or slice with less than or greater than operators")
		}
		placeholder, err := r.emitValueOrBinding(val)
		if err != nil {
			return "", err
		}
		exprs = append(exprs, fmt.Sprintf("%s %s %s", key, opr, placeholder))
	}
	return strings.Join(exprs, " AND "), nil
}

func (r *renderContext) renderConjunction(c conj, sep, defaultExpr string) (string, error) {
	if len(c) == 0 {
		return defaultExpr, nil
	}
	var parts []string
	for _, sqlizer := range c {
		partSQL, err := r.renderSqlizer(sqlizer)
		if err != nil {
			return "", err
		}
		if partSQL != "" {
			parts = append(parts, partSQL)
		}
	}
	if len(parts) > 0 {
		return fmt.Sprintf("(%s)", strings.Join(parts, sep)), nil
	}
	return "", nil
}

func (r *renderContext) renderCaseData(d *caseData) (string, error) {
	if d == nil {
		return "", errors.New("squirrel: nil case expression")
	}
	if len(d.WhenParts) == 0 {
		return "", errors.New("case expression must contain at lease one WHEN clause")
	}

	var buf bytes.Buffer
	buf.WriteString("CASE ")
	applySqlizer := func(sqlizer Sqlizer) error {
		if sqlizer == nil {
			return nil
		}
		sql, err := r.renderSqlizer(sqlizer)
		if err != nil {
			return err
		}
		buf.WriteString(sql)
		buf.WriteByte(' ')
		return nil
	}
	if err := applySqlizer(d.What); err != nil {
		return "", err
	}
	for _, p := range d.WhenParts {
		buf.WriteString("WHEN ")
		if err := applySqlizer(p.when); err != nil {
			return "", err
		}
		buf.WriteString("THEN ")
		if err := applySqlizer(p.then); err != nil {
			return "", err
		}
	}
	if d.Else != nil {
		buf.WriteString("ELSE ")
		if err := applySqlizer(d.Else); err != nil {
			return "", err
		}
	}
	buf.WriteString("END")
	return buf.String(), nil
}

func (r *renderContext) renderSelectData(d *selectData) (string, error) {
	if len(d.Columns) == 0 {
		return "", fmt.Errorf("select statements must have at least one result column")
	}

	var buf bytes.Buffer
	if len(d.Prefixes) > 0 {
		if err := r.appendParts(d.Prefixes, &buf, " "); err != nil {
			return "", err
		}
		buf.WriteString(" ")
	}

	buf.WriteString("SELECT ")
	if len(d.Options) > 0 {
		buf.WriteString(strings.Join(d.Options, " "))
		buf.WriteString(" ")
	}
	if len(d.Columns) > 0 {
		if err := r.appendParts(d.Columns, &buf, ", "); err != nil {
			return "", err
		}
	}
	if d.From != nil {
		buf.WriteString(" FROM ")
		if err := r.appendParts([]Sqlizer{d.From}, &buf, ""); err != nil {
			return "", err
		}
	}
	if len(d.Joins) > 0 {
		buf.WriteString(" ")
		if err := r.appendParts(d.Joins, &buf, " "); err != nil {
			return "", err
		}
	}
	if len(d.WhereParts) > 0 {
		buf.WriteString(" WHERE ")
		if err := r.appendParts(d.WhereParts, &buf, " AND "); err != nil {
			return "", err
		}
	}
	if len(d.GroupBys) > 0 {
		buf.WriteString(" GROUP BY ")
		buf.WriteString(strings.Join(d.GroupBys, ", "))
	}
	if len(d.HavingParts) > 0 {
		buf.WriteString(" HAVING ")
		if err := r.appendParts(d.HavingParts, &buf, " AND "); err != nil {
			return "", err
		}
	}
	if len(d.OrderByParts) > 0 {
		buf.WriteString(" ORDER BY ")
		if err := r.appendParts(d.OrderByParts, &buf, ", "); err != nil {
			return "", err
		}
	}
	if len(d.Limit) > 0 {
		buf.WriteString(" LIMIT ")
		buf.WriteString(d.Limit)
	}
	if len(d.Offset) > 0 {
		buf.WriteString(" OFFSET ")
		buf.WriteString(d.Offset)
	}
	if len(d.Suffixes) > 0 {
		buf.WriteString(" ")
		if err := r.appendParts(d.Suffixes, &buf, " "); err != nil {
			return "", err
		}
	}
	return buf.String(), nil
}

func (r *renderContext) renderInsertData(d *insertData) (string, error) {
	if len(d.Into) == 0 {
		return "", errors.New("insert statements must specify a table")
	}
	if len(d.Values) == 0 && d.Select == nil {
		return "", errors.New("insert statements must have at least one set of values or select clause")
	}

	var buf bytes.Buffer
	if len(d.Prefixes) > 0 {
		if err := r.appendParts(d.Prefixes, &buf, " "); err != nil {
			return "", err
		}
		buf.WriteString(" ")
	}
	if d.StatementKeyword == "" {
		buf.WriteString("INSERT ")
	} else {
		buf.WriteString(d.StatementKeyword)
		buf.WriteString(" ")
	}
	if len(d.Options) > 0 {
		buf.WriteString(strings.Join(d.Options, " "))
		buf.WriteString(" ")
	}
	buf.WriteString("INTO ")
	buf.WriteString(d.Into)
	buf.WriteString(" ")
	if len(d.Columns) > 0 {
		buf.WriteString("(")
		buf.WriteString(strings.Join(d.Columns, ","))
		buf.WriteString(") ")
	}

	if d.Select != nil {
		sql, err := r.renderSqlizer(d.Select)
		if err != nil {
			return "", err
		}
		buf.WriteString(sql)
	} else {
		if len(d.Values) == 0 {
			return "", errors.New("values for insert statements are not set")
		}
		buf.WriteString("VALUES ")
		rows := make([]string, len(d.Values))
		for rowIdx, row := range d.Values {
			cells := make([]string, len(row))
			for cellIdx, val := range row {
				if b, ok := bindingValue(val); ok {
					if b == nil {
						return "", errors.New("squirrel: nil *Binding")
					}
					cells[cellIdx] = r.emitBinding(b)
					continue
				}
				if vs, ok := val.(Sqlizer); ok {
					sql, err := r.renderSqlizer(vs)
					if err != nil {
						return "", err
					}
					cells[cellIdx] = sql
				} else {
					cells[cellIdx] = r.emitPlain(val)
				}
			}
			rows[rowIdx] = fmt.Sprintf("(%s)", strings.Join(cells, ","))
		}
		buf.WriteString(strings.Join(rows, ","))
	}

	if len(d.Suffixes) > 0 {
		buf.WriteString(" ")
		if err := r.appendParts(d.Suffixes, &buf, " "); err != nil {
			return "", err
		}
	}
	return buf.String(), nil
}

func (r *renderContext) renderUpdateData(d *updateData) (string, error) {
	if len(d.Table) == 0 {
		return "", fmt.Errorf("update statements must specify a table")
	}
	if len(d.SetClauses) == 0 {
		return "", fmt.Errorf("update statements must have at least one Set clause")
	}

	var buf bytes.Buffer
	if len(d.Prefixes) > 0 {
		if err := r.appendParts(d.Prefixes, &buf, " "); err != nil {
			return "", err
		}
		buf.WriteString(" ")
	}
	buf.WriteString("UPDATE ")
	buf.WriteString(d.Table)
	buf.WriteString(" SET ")

	setSQLs := make([]string, len(d.SetClauses))
	for i, sc := range d.SetClauses {
		var valSQL string
		if b, ok := bindingValue(sc.value); ok {
			if b == nil {
				return "", errors.New("squirrel: nil *Binding")
			}
			valSQL = r.emitBinding(b)
		} else if vs, ok := sc.value.(Sqlizer); ok {
			sql, err := r.renderSqlizer(vs)
			if err != nil {
				return "", err
			}
			if _, ok := vs.(SelectBuilder); ok {
				valSQL = fmt.Sprintf("(%s)", sql)
			} else {
				valSQL = sql
			}
		} else {
			valSQL = r.emitPlain(sc.value)
		}
		setSQLs[i] = fmt.Sprintf("%s = %s", sc.column, valSQL)
	}
	buf.WriteString(strings.Join(setSQLs, ", "))

	if d.From != nil {
		buf.WriteString(" FROM ")
		if err := r.appendParts([]Sqlizer{d.From}, &buf, ""); err != nil {
			return "", err
		}
	}
	if len(d.WhereParts) > 0 {
		buf.WriteString(" WHERE ")
		if err := r.appendParts(d.WhereParts, &buf, " AND "); err != nil {
			return "", err
		}
	}
	if len(d.OrderBys) > 0 {
		buf.WriteString(" ORDER BY ")
		buf.WriteString(strings.Join(d.OrderBys, ", "))
	}
	if len(d.Limit) > 0 {
		buf.WriteString(" LIMIT ")
		buf.WriteString(d.Limit)
	}
	if len(d.Offset) > 0 {
		buf.WriteString(" OFFSET ")
		buf.WriteString(d.Offset)
	}
	if len(d.Suffixes) > 0 {
		buf.WriteString(" ")
		if err := r.appendParts(d.Suffixes, &buf, " "); err != nil {
			return "", err
		}
	}
	return buf.String(), nil
}

func (r *renderContext) renderDeleteData(d *deleteData) (string, error) {
	if len(d.From) == 0 {
		return "", fmt.Errorf("delete statements must specify a From table")
	}

	var buf bytes.Buffer
	if len(d.Prefixes) > 0 {
		if err := r.appendParts(d.Prefixes, &buf, " "); err != nil {
			return "", err
		}
		buf.WriteString(" ")
	}
	buf.WriteString("DELETE FROM ")
	buf.WriteString(d.From)
	if len(d.WhereParts) > 0 {
		buf.WriteString(" WHERE ")
		if err := r.appendParts(d.WhereParts, &buf, " AND "); err != nil {
			return "", err
		}
	}
	if len(d.OrderBys) > 0 {
		buf.WriteString(" ORDER BY ")
		buf.WriteString(strings.Join(d.OrderBys, ", "))
	}
	if len(d.Limit) > 0 {
		buf.WriteString(" LIMIT ")
		buf.WriteString(d.Limit)
	}
	if len(d.Offset) > 0 {
		buf.WriteString(" OFFSET ")
		buf.WriteString(d.Offset)
	}
	if len(d.Suffixes) > 0 {
		buf.WriteString(" ")
		if err := r.appendParts(d.Suffixes, &buf, " "); err != nil {
			return "", err
		}
	}
	return buf.String(), nil
}

// renderRootWithBindings renders a built-in Sqlizer with the given outermost
// placeholder format and returns a fresh args slice.
func renderRootWithBindings(value interface{}, format PlaceholderFormat) (string, []interface{}, error) {
	ctx, err := newRenderContext(format)
	if err != nil {
		return "", nil, err
	}

	s, ok := value.(Sqlizer)
	if !ok {
		return "", nil, fmt.Errorf("squirrel: cannot render %T with BindOnce", value)
	}
	sql, err := ctx.renderSqlizer(s)
	if err != nil {
		return "", nil, err
	}
	if err := ctx.checkArgs(); err != nil {
		return "", nil, err
	}
	return sql, ctx.args, nil
}

// checkArgs ensures a *Binding object is never handed back as a database value.
// Built-in rendering always replaces bindings with their wrapped value; an
// object can only survive here when a built-in node had more args than
// placeholders and left a binding unbound.
func (r *renderContext) checkArgs() error {
	for _, arg := range r.args {
		if _, ok := arg.(*Binding); ok {
			return ErrUnsupportedBindingArg
		}
	}
	return nil
}

func sqlizersContainBinding(sqlizers []Sqlizer) bool {
	for _, s := range sqlizers {
		if containsBinding(s) {
			return true
		}
	}
	return false
}

func mapValuesContainBinding(m map[string]interface{}) bool {
	for _, v := range m {
		if containsBinding(v) {
			return true
		}
	}
	return false
}

func valuesContainBinding(values interface{}) bool {
	v := reflect.ValueOf(values)
	if !v.IsValid() {
		return false
	}
	if v.Kind() != reflect.Array && v.Kind() != reflect.Slice {
		return false
	}
	for i := 0; i < v.Len(); i++ {
		if containsBinding(v.Index(i).Interface()) {
			return true
		}
	}
	return false
}

func selectDataContainsBinding(d selectData) bool {
	return sqlizersContainBinding(d.Prefixes) ||
		sqlizersContainBinding(d.Columns) ||
		containsBinding(d.From) ||
		sqlizersContainBinding(d.Joins) ||
		sqlizersContainBinding(d.WhereParts) ||
		sqlizersContainBinding(d.HavingParts) ||
		sqlizersContainBinding(d.OrderByParts) ||
		sqlizersContainBinding(d.Suffixes)
}

func insertDataContainsBinding(d insertData) bool {
	if sqlizersContainBinding(d.Prefixes) || sqlizersContainBinding(d.Suffixes) {
		return true
	}
	for _, row := range d.Values {
		for _, val := range row {
			if containsBinding(val) {
				return true
			}
		}
	}
	return d.Select != nil && containsBinding(d.Select)
}

func updateDataContainsBinding(d updateData) bool {
	for _, sc := range d.SetClauses {
		if containsBinding(sc.value) {
			return true
		}
	}
	return sqlizersContainBinding(d.Prefixes) ||
		containsBinding(d.From) ||
		sqlizersContainBinding(d.WhereParts) ||
		sqlizersContainBinding(d.Suffixes)
}

func deleteDataContainsBinding(d deleteData) bool {
	return sqlizersContainBinding(d.Prefixes) ||
		sqlizersContainBinding(d.WhereParts) ||
		sqlizersContainBinding(d.Suffixes)
}

func caseDataContainsBinding(d caseData) bool {
	if containsBinding(d.What) {
		return true
	}
	for _, p := range d.WhenParts {
		if containsBinding(p.when) || containsBinding(p.then) {
			return true
		}
	}
	return containsBinding(d.Else)
}

// containsBinding reports whether a built-in squirrel value tree contains a
// *Binding. Third-party Sqlizer implementations are deliberately opaque: their
// internals are not inspected.
func containsBinding(value interface{}) bool {
	switch v := value.(type) {
	case nil:
		return false

	case *Binding:
		return true

	case part:
		return containsBinding(v.pred) || containsBinding(v.args)
	case *part:
		return v != nil && (containsBinding(v.pred) || containsBinding(v.args))
	case wherePart:
		return containsBinding(part(v))
	case *wherePart:
		return v != nil && containsBinding(part(*v))

	case expr:
		return containsBinding(v.args)
	case *expr:
		return v != nil && containsBinding(v.args)
	case concatExpr:
		for _, p := range v {
			if containsBinding(p) {
				return true
			}
		}
		return false
	case aliasExpr:
		return containsBinding(v.expr)

	case Eq:
		return mapValuesContainBinding(map[string]interface{}(v))
	case map[string]interface{}:
		return mapValuesContainBinding(v)
	case NotEq:
		return mapValuesContainBinding(map[string]interface{}(v))
	case Like:
		return mapValuesContainBinding(map[string]interface{}(v))
	case NotLike:
		return mapValuesContainBinding(map[string]interface{}(v))
	case ILike:
		return mapValuesContainBinding(map[string]interface{}(v))
	case NotILike:
		return mapValuesContainBinding(map[string]interface{}(v))
	case Lt:
		return mapValuesContainBinding(map[string]interface{}(v))
	case LtOrEq:
		return mapValuesContainBinding(map[string]interface{}(v))
	case Gt:
		return mapValuesContainBinding(map[string]interface{}(v))
	case GtOrEq:
		return mapValuesContainBinding(map[string]interface{}(v))

	case conj:
		return sqlizersContainBinding([]Sqlizer(v))
	case And:
		return sqlizersContainBinding([]Sqlizer(v))
	case Or:
		return sqlizersContainBinding([]Sqlizer(v))

	case CaseBuilder:
		return caseDataContainsBinding(builder.GetStruct(v).(caseData))
	case caseData:
		return caseDataContainsBinding(v)
	case *caseData:
		return v != nil && caseDataContainsBinding(*v)

	case SelectBuilder:
		return selectDataContainsBinding(builder.GetStruct(v).(selectData))
	case selectData:
		return selectDataContainsBinding(v)
	case *SelectBuilder:
		return v != nil && selectDataContainsBinding(builder.GetStruct(*v).(selectData))
	case *selectData:
		return v != nil && selectDataContainsBinding(*v)

	case InsertBuilder:
		return insertDataContainsBinding(builder.GetStruct(v).(insertData))
	case insertData:
		return insertDataContainsBinding(v)
	case *InsertBuilder:
		return v != nil && insertDataContainsBinding(builder.GetStruct(*v).(insertData))
	case *insertData:
		return v != nil && insertDataContainsBinding(*v)

	case UpdateBuilder:
		return updateDataContainsBinding(builder.GetStruct(v).(updateData))
	case updateData:
		return updateDataContainsBinding(v)
	case *UpdateBuilder:
		return v != nil && updateDataContainsBinding(builder.GetStruct(*v).(updateData))
	case *updateData:
		return v != nil && updateDataContainsBinding(*v)

	case DeleteBuilder:
		return deleteDataContainsBinding(builder.GetStruct(v).(deleteData))
	case deleteData:
		return deleteDataContainsBinding(v)
	case *DeleteBuilder:
		return v != nil && deleteDataContainsBinding(builder.GetStruct(*v).(deleteData))
	case *deleteData:
		return v != nil && deleteDataContainsBinding(*v)

	case []interface{}, []Sqlizer:
		return valuesContainBinding(v)
	case [][]interface{}:
		for _, row := range v {
			if valuesContainBinding(row) {
				return true
			}
		}
		return false
	}
	return false
}
