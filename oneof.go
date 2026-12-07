package graphql

import (
	"fmt"
	"sort"
	"strings"

	"github.com/graphql-go/graphql/gqlerrors"
	"github.com/graphql-go/graphql/language/ast"
)

// OneOf Input Objects (GraphQL September 2025) support lookup-style arguments
// such as "find by email or by id": a OneOf input object accepts exactly one
// of its member fields, and the selected value must be non-null.
//
// The rules below are enforced at three layers, all inside this package:
//
//   - Schema construction (validateOneOfInputObject): a OneOf type may only
//     declare nullable member fields and may not declare member default
//     values. Violations fail NewSchema / Schema.AppendType with an error
//     naming the type and the offending field.
//   - Document validation (oneOfLiteralMessages via isValidLiteralValue and
//     the OneOf member-variable check in VariablesInAllowedPositionRule):
//     query literals and variable default values are checked against the raw
//     AST before any coercion.
//   - Variable coercion (oneOfMapMessages via isValidInputValue): values
//     supplied through the VariableValues map (including whole OneOf objects
//     passed by variable and OneOf objects nested inside ordinary objects or
//     lists) are checked against the raw provided map before field coercion.
//
// The structural checks deliberately inspect the actually provided keys and
// values before coercion. A null entry must not be dropped by coercion, a
// default must not be filled in, and a custom scalar returning nil must not
// be able to turn an illegal OneOf value into a legal one.

// validateOneOfInputObject enforces the type-system constraints of a OneOf
// input object when the schema is built. It returns an error describing every
// violation, each message naming both the OneOf type and its field.
func validateOneOfInputObject(ttype *InputObject) error {
	if ttype == nil || !ttype.IsOneOf() {
		return nil
	}

	fields := ttype.Fields()
	fieldNames := make([]string, 0, len(fields))
	for fieldName := range fields {
		fieldNames = append(fieldNames, fieldName)
	}
	sort.Strings(fieldNames)

	var problems []string
	for _, fieldName := range fieldNames {
		field := fields[fieldName]
		if field == nil {
			continue
		}

		// Every OneOf member must be nullable: the selected member is itself
		// required to carry a non-null value at use site, so a NonNull member
		// would make the "exactly one non-null key" rule redundant and is
		// rejected at schema construction.
		if _, nonNull := field.Type.(*NonNull); nonNull {
			problems = append(problems, fmt.Sprintf(
				`OneOf input object "%v" field "%v" must be nullable but is declared as "%v".`,
				ttype.Name(), fieldName, field.Type))
		}

		// OneOf members must not have default values. DefaultValueSet carries
		// an explicitly declared default of nil; a non-nil DefaultValue is
		// always treated as a set default for backwards compatibility with
		// callers that never set the flag.
		if field.DefaultValueSet || field.DefaultValue != nil {
			problems = append(problems, fmt.Sprintf(
				`OneOf input object "%v" field "%v" must not declare a default value.`,
				ttype.Name(), fieldName))
		}
	}

	if len(problems) == 0 {
		return nil
	}
	return gqlerrors.NewFormattedError(strings.Join(problems, "\n"))
}

// oneOfMapMessages checks the OneOf structural rules against a raw runtime
// input map (for example a value from VariableValues). The map is inspected
// as provided: absent keys are absent, explicit nil values are present and
// null. Callers must invoke this before coercing individual fields.
func oneOfMapMessages(ttype *InputObject, valueMap map[string]interface{}) []string {
	providedNames := make([]string, 0, len(valueMap))
	for name := range valueMap {
		providedNames = append(providedNames, name)
	}
	sort.Strings(providedNames)

	if len(providedNames) == 0 {
		return []string{fmt.Sprintf(
			`OneOf input object "%v" must provide exactly one field, but no fields were provided.`,
			ttype.Name())}
	}
	if len(providedNames) > 1 {
		return []string{fmt.Sprintf(
			`OneOf input object "%v" must provide exactly one field, but %d fields were provided: %v.`,
			ttype.Name(), len(providedNames), quoteFieldNames(providedNames))}
	}

	selected := providedNames[0]
	if isNullish(valueMap[selected]) {
		return []string{fmt.Sprintf(
			`OneOf input object "%v" field "%v" must have a non-null value, but found null.`,
			ttype.Name(), selected)}
	}
	return nil
}

// oneOfLiteralMessages checks the OneOf structural rules against a raw
// ObjectValue AST (query literal or variable default). A NullValue node is
// an explicit null and is rejected. A Variable node is not a literal null;
// the rule that a variable used directly in a OneOf member position must be
// declared non-null is enforced by VariablesInAllowedPositionRule.
func oneOfLiteralMessages(ttype *InputObject, obj *ast.ObjectValue) []string {
	if obj == nil {
		return []string{fmt.Sprintf(`Expected OneOf input object "%v", found not an object.`, ttype.Name())}
	}

	fieldByName := map[string]*ast.ObjectField{}
	providedNames := []string{}
	for _, field := range obj.Fields {
		if field == nil || field.Name == nil {
			continue
		}
		name := field.Name.Value
		if _, seen := fieldByName[name]; !seen {
			providedNames = append(providedNames, name)
		}
		fieldByName[name] = field
	}
	sort.Strings(providedNames)

	if len(providedNames) == 0 {
		return []string{fmt.Sprintf(
			`OneOf input object "%v" must provide exactly one field, but no fields were provided.`,
			ttype.Name())}
	}
	if len(providedNames) > 1 {
		return []string{fmt.Sprintf(
			`OneOf input object "%v" must provide exactly one field, but %d fields were provided: %v.`,
			ttype.Name(), len(providedNames), quoteFieldNames(providedNames))}
	}

	selected := providedNames[0]
	if field := fieldByName[selected]; field != nil && field.Value != nil {
		// This parser version rejects `null` literals at parse time, so a
		// NullValue node never reaches validation through RequestString; the
		// kind check keeps the rule correct for programmatically built ASTs
		// and future parser support.
		if field.Value.GetKind() == "NullValue" {
			return []string{fmt.Sprintf(
				`OneOf input object "%v" field "%v" must have a non-null value, but found null.`,
				ttype.Name(), selected)}
		}
	}
	return nil
}

func quoteFieldNames(names []string) string {
	quoted := make([]string, len(names))
	for i, name := range names {
		quoted[i] = fmt.Sprintf(`"%v"`, name)
	}
	return strings.Join(quoted, ", ")
}
