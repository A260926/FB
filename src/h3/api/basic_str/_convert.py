from ... import _cy

_in_scalar = _cy.str_to_int
_out_scalar = _cy.int_to_str


def _in_collection(cells):
    # Convert straight into the integer buffer rather than building an
    # intermediate list of parsed integers.
    return _cy.strs_to_mv(cells)


def _out_collection(mv):
    return _cy.mv_to_strs(mv)
