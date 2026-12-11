from array import array

from ... import _cy

# ``_cy.str_to_int`` is the strict 4.5.1-compatible parser installed by
# ``h3/_cy/__init__.py`` (it replaces the lenient C/sscanf implementation
# for the string-facing API).
_in_scalar = _cy.str_to_int
_out_scalar = _cy.int_to_str

# The Cython bulk entry points declare ``const H3int[:]`` memoryview
# arguments and therefore accept any PEP 3118 buffer of uint64 values --
# the numpy and memoryview integer APIs already pass such buffers directly.
# A stdlib ``array('Q')`` is the compact, dependency-free equivalent
# (8 bytes per index).  Probe the binding once: when the local Cython build
# accepts the array format, ``_in_collection`` returns the packed array
# itself (zero copy, one native buffer); otherwise fall back to the
# established ``iter_to_mv`` bridge, which copies into the typed memoryview
# the entry points return/expect.
_DIRECT_UINT64_BUFFER = True
try:
    _cy.compact_cells(array('Q'))
except Exception:  # pragma: no cover - platform/Cython-build dependent
    _DIRECT_UINT64_BUFFER = False


def _in_collection(cells):
    # Pack every parsed index directly into a compact native uint64 array
    # (8 bytes per element).  The previous implementation materialized a
    # Python list of boxed ints (~32 bytes per element plus list pointers)
    # and then copied it into a second buffer via iter_to_mv, so a
    # multi-million-cell export peaked at tens of MiB of Python-side
    # temporary objects per million cells.  The packed array keeps that
    # temporary footprint to the raw index width and the parse loop runs
    # without the per-element Cython/ASCII-encode round trip.
    vals = array('Q')
    append = vals.append
    parse = _in_scalar

    for h in cells:
        append(parse(h))

    if _DIRECT_UINT64_BUFFER:
        return vals

    return _cy.iter_to_mv(vals)


def _out_collection(mv):
    # The string API contract is a Python ``list`` of plain ``str`` cells.
    # Every memoryview element is a non-negative uint64 H3 index, so
    # ``hex(h)[2:]`` is exactly the lowercase, unpadded hex encoding that
    # ``_cy.int_to_str`` produces (``'{:x}'.format(x)``), while the builtin
    # ``hex`` + slice avoids the per-item format-spec machinery and the
    # Cython wrapper/generator frames of the previous implementation.
    return [hex(h)[2:] for h in mv]
