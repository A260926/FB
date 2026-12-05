package project

import "fmt"

// MillimetersPerInch is the exact international inch.
const MillimetersPerInch = 25.4

// ToMillimeters converts a value entered in the given unit to the stored
// millimetre representation.
func ToMillimeters(value float64, unit string) (float64, error) {
	switch unit {
	case UnitMillimeters:
		return value, nil
	case UnitInches:
		return value * MillimetersPerInch, nil
	default:
		return 0, fmt.Errorf("project: unsupported unit %q", unit)
	}
}

// FromMillimeters converts a stored millimetre value for display in the
// given unit.
func FromMillimeters(value float64, unit string) (float64, error) {
	switch unit {
	case UnitMillimeters:
		return value, nil
	case UnitInches:
		return value / MillimetersPerInch, nil
	default:
		return 0, fmt.Errorf("project: unsupported unit %q", unit)
	}
}

// SwitchUnits changes the display/entry unit only. Stored coordinates are
// always millimetres and are never rescaled: toggling mm↔in while editing
// must not multiply old points a second time. Only the label changes.
func (p *Project) SwitchUnits(unit string) error {
	if unit != UnitMillimeters && unit != UnitInches {
		return fmt.Errorf("project: unsupported unit %q", unit)
	}
	p.Units = unit
	return nil
}
