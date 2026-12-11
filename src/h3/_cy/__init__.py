# flake8: noqa

"""
This module should serve as the interface between the C/Cython code and
the Python code. That is, it is an internal API.
This module should import all the Cython functions we
intend to expose to be used in pure Python code, and each of the H3-py
APIs should *only* reference functions and symbols listed here.

These functions should handle input validation, guard against the
possibility of segfaults, raise appropriate errors, and handle memory
management. The API wrapping code around this should focus on the cosmetic
function interface and input conversion (string to int, for instance).
"""

from .cells import (
    is_valid_index,
    is_valid_cell,
    is_pentagon,
    get_base_cell_number,
    get_resolution,
    get_index_digit,
    construct_cell,
    cell_to_parent,
    grid_distance,
    grid_disk,
    grid_ring,
    cell_to_children_size,
    cell_to_children,
    cell_to_child_pos,
    child_pos_to_cell,
    compact_cells,
    uncompact_cells,
    get_num_cells,
    average_hexagon_area,
    cell_area,
    grid_path_cells,
    is_res_class_iii,
    get_pentagons,
    get_res0_cells,
    cell_to_center_child,
    get_icosahedron_faces,
    cell_to_local_ij,
    local_ij_to_cell,
)

from .edges import (
    are_neighbor_cells,
    cells_to_directed_edge,
    is_valid_directed_edge,
    get_directed_edge_origin,
    get_directed_edge_destination,
    directed_edge_to_cells,
    origin_to_directed_edges,
    average_hexagon_edge_length,
    edge_length,
)

from .latlng import (
    latlng_to_cell,
    cell_to_latlng,
    polygon_to_cells,
    polygons_to_cells,
    polygon_to_cells_experimental,
    polygons_to_cells_experimental,
    cell_to_boundary,
    directed_edge_to_boundary,
    great_circle_distance,
)

from .vertex import (
    cell_to_vertex,
    cell_to_vertexes,
    vertex_to_latlng,
    is_valid_vertex,
)

from .to_multipoly import (
    cells_to_multi_polygon
)

from .util import (
    c_version,
    # The Cython/C parser is kept under a private alias; the public
    # ``str_to_int`` symbol of this package is replaced below by the
    # strict, 4.5.1-compatible Python parser.
    str_to_int as _cy_str_to_int,
    int_to_str,
)

from .memory import (
    iter_to_mv,
)

from .error_system import (
    UnknownH3ErrorCode,
    H3BaseException,

    H3GridNavigationError,
    H3MemoryError,
    H3ValueError,

    H3FailedError,
    H3DomainError,
    H3LatLngDomainError,
    H3ResDomainError,
    H3CellInvalidError,
    H3DirEdgeInvalidError,
    H3UndirEdgeInvalidError,
    H3VertexInvalidError,
    H3PentagonError,
    H3DuplicateInputError,
    H3NotNeighborsError,
    H3ResMismatchError,
    H3MemoryAllocError,
    H3MemoryBoundsError,
    H3OptionInvalidError,
    H3IndexInvalidError,
    H3BaseCellDomainError,
    H3DigitDomainError,
    H3DeletedDigitError,

    get_H3_ERROR_END,
    error_code_to_exception,
)


# ---------------------------------------------------------------------------
# String-index parsing
#
# Every string-facing API resolves ``_cy.str_to_int`` (the shared API
# wrappers call it directly and ``h3.api.basic_str._convert`` binds it as
# ``_in_scalar``).  The Cython implementation in ``util.pyx`` forwards to the
# C library ``stringToH3``, which parses a hex *prefix* with ``sscanf`` and
# silently stops at the first non-hex character; it also encodes ``str``
# input as ASCII first, so Unicode forms such as full-width digits fail with
# ``UnicodeEncodeError``.
#
# The parser below restores the PyPI h3-py 4.5.1 behaviour that the nightly
# export relies on:
#
#   * canonical ASCII hex (upper/lower case, optional ``0x`` prefix) parses;
#   * PEP 515 underscore grouping (e.g. ``'89754e64_993ffff'``) parses;
#   * Unicode full-width digits/letters fold to ASCII via NFKC and parse;
#   * trailing garbage / otherwise malformed strings raise ``ValueError``;
#   * values outside the unsigned 64-bit range (including negatives and
#     ``'10000000000000000'``) raise ``OverflowError``, the same boundary the
#     integer memoryview conversions enforce and that the ``is_valid_*``
#     wrappers catch to return ``False``.
#
# It is pure Python (standard library only) and also avoids the per-call
# ASCII encode / C round trip on the hot collection path.
# ---------------------------------------------------------------------------
import unicodedata as _unicodedata

_UINT64_MAX = (1 << 64) - 1


def str_to_int(h):
    """Convert a hexadecimal H3 index string to an unsigned 64-bit int.

    Parameters
    ----------
    h : str or bytes
        Hexadecimal index, optionally grouped with underscores or written
        with Unicode full-width digits.

    Returns
    -------
    int
        Unsigned 64-bit H3 index.

    Raises
    ------
    TypeError
        If ``h`` is neither ``str`` nor ``bytes``.
    ValueError
        If ``h`` is not a valid hexadecimal index string.
    OverflowError
        If the parsed value does not fit in an unsigned 64-bit integer.
    """
    if isinstance(h, str):
        # The common case is pure ASCII; int(..., 16) is a strict parser
        # (unlike sscanf it rejects trailing characters) and natively
        # accepts the PEP 515 underscore grouping.
        try:
            x = int(h, 16)
        except ValueError:
            # Retry after NFKC folding so full-width digits/letters
            # (U+FF10..U+FF19, U+FF21..FF26, U+FF41..FF46, ...) become
            # their ASCII hex equivalents.  Malformed ASCII input fails
            # here again and is reported as an invalid H3 string.
            try:
                x = int(_unicodedata.normalize('NFKC', h), 16)
            except ValueError:
                raise ValueError('Invalid H3 index string: {!r}'.format(h))
    elif isinstance(h, bytes):
        try:
            x = int(h, 16)
        except ValueError:
            raise ValueError('Invalid H3 index string: {!r}'.format(h))
    else:
        raise TypeError(
            'H3 index must be str or bytes, not {}'.format(type(h).__name__)
        )

    if x < 0 or x > _UINT64_MAX:
        raise OverflowError(
            'H3 index is outside the unsigned 64-bit range: {!r}'.format(h)
        )

    return x
