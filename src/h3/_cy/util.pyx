# cython: freethreading_compatible=True
from cpython.bytes cimport (
    PyBytes_AS_STRING,
    PyBytes_Check,
    PyBytes_GET_SIZE,
)
from cpython.exc cimport PyErr_Clear
from cpython.list cimport PyList_CheckExact, PyList_GET_ITEM
from cpython.object cimport PyObject, PyObject_LengthHint
from cpython.tuple cimport PyTuple_CheckExact, PyTuple_GET_ITEM
from cpython.unicode cimport (
    PyUnicode_AsUTF8AndSize,
    PyUnicode_Check,
    PyUnicode_FromStringAndSize,
    PyUnicode_GET_LENGTH,
    PyUnicode_READ_CHAR,
)
from libc.stdlib cimport (
    free as h3_free,
    malloc as h3_malloc,
    realloc as h3_realloc,
)

from .h3lib cimport (
    H3int,
    H3str,
    isValidCell,
    isValidDirectedEdge,
    isValidVertex,
    isValidIndex,
)

from .memory cimport empty_memory_view, mv_from_ptr

cimport h3lib

from .error_system import (
    H3ResDomainError,
    H3DomainError,
    H3DirEdgeInvalidError,
    H3CellInvalidError,
    H3VertexInvalidError,
    H3IndexInvalidError,
)

# Must match EARTH_RADIUS_KM in h3lib's constants.h, which is not part of the
# public h3api.h header. Used to convert km based averages to radians.
EARTH_RADIUS_KM = 6371.007180918475

cdef h3lib.LatLng deg2coord(double lat, double lng) nogil:
    cdef:
        h3lib.LatLng c

    c.lat = h3lib.degsToRads(lat)
    c.lng = h3lib.degsToRads(lng)

    return c


cdef (double, double) coord2deg(h3lib.LatLng c) nogil:
    return (
        h3lib.radsToDegs(c.lat),
        h3lib.radsToDegs(c.lng)
    )


cpdef basestring c_version():
    v = (
        h3lib.H3_VERSION_MAJOR,
        h3lib.H3_VERSION_MINOR,
        h3lib.H3_VERSION_PATCH,
    )

    return '{}.{}.{}'.format(*v)


cdef inline int _hex_digit(unsigned char c) noexcept nogil:
    """ Value of an ASCII hex digit, or -1 if `c` isn't one. """
    if 48 <= c <= 57:      # '0'..'9'
        return c - 48
    if 97 <= c <= 102:     # 'a'..'f'
        return c - 87
    if 65 <= c <= 70:      # 'A'..'F'
        return c - 55
    return -1


cdef inline bint _parse_hex_digits(
    const char *s,
    Py_ssize_t n,
    H3int *out,
) noexcept nogil:
    """Parse a plain, positive hex string of at most 16 ASCII digits.

    Returns ``False`` (leaving `out` untouched) for anything outside that
    narrow shape, so the caller can defer to Python's ``int(s, 16)`` and
    match its parsing and exception behavior exactly.
    """
    cdef:
        Py_ssize_t i
        H3int x = 0
        int d

    if n == 0 or n > 16:
        return False

    for i in range(n):
        d = _hex_digit(<unsigned char>s[i])
        if d < 0:
            return False
        x = (x << 4) | <H3int>d

    out[0] = x
    return True


cpdef H3int str_to_int(H3str h) except? 0:
    """Parse a hexadecimal H3 index string into a 64-bit integer.

    Has the same parsing rules and raises the same exceptions as
    ``int(h, 16)``; the common case (a short ASCII hex string) is parsed
    directly without creating intermediate Python objects.
    """
    cdef:
        H3int x
        Py_UCS4 c
        const char *buf
        Py_ssize_t n
        Py_ssize_t byte_len
        int d

    if PyUnicode_Check(h):
        n = PyUnicode_GET_LENGTH(h)
        if n <= 16:
            if n == 1:
                c = PyUnicode_READ_CHAR(h, 0)
                if c < 128:
                    d = _hex_digit(<unsigned char>c)
                    if d >= 0:
                        return <H3int>d
            else:
                buf = PyUnicode_AsUTF8AndSize(h, &byte_len)
                if buf == NULL:
                    # Lone surrogates can't be encoded; `int()` rejects them.
                    PyErr_Clear()
                elif _parse_hex_digits(buf, byte_len, &x):
                    return x
    elif PyBytes_Check(h):
        if _parse_hex_digits(PyBytes_AS_STRING(h), PyBytes_GET_SIZE(h), &x):
            return x

    # Slow path: let Python's own parser define the exact semantics,
    # including which exception (and message) is raised for bad input.
    # The conversion to the unsigned 64-bit return type is what raises
    # OverflowError for negative or too-large indices, matching the
    # behavior of the released package.
    return int(h, 16)


cdef inline basestring _int_to_str(H3int x):
    cdef:
        char buf[16]
        int i = 16
        int d

    if x == 0:
        return '0'

    while x:
        d = <int>(x & 0xf)
        i -= 1
        buf[i] = <char>(48 + d if d < 10 else 87 + d)
        x >>= 4

    return PyUnicode_FromStringAndSize(&buf[i], 16 - i)


cpdef H3str int_to_str(H3int x):
    """ Convert H3 integer to hex string representation

    Need to be careful in Python 2 because `hex(x)` may return a string
    with a trailing `L` character (denoting a "large" integer).
    The formatting approach below avoids that.

    Also need to be careful about unicode/str differences.
    """
    return _int_to_str(x)


cpdef H3int[:] strs_to_mv(cells) except *:
    """Convert an iterable of H3 hex strings to a memoryview of integers.

    Equivalent to `iter_to_mv([str_to_int(h) for h in cells])`, but writes
    each parsed value straight into the output buffer instead of building an
    intermediate Python list of integers.
    """
    cdef:
        H3int* ptr
        Py_ssize_t n = 0
        Py_ssize_t i
        Py_ssize_t cap
        Py_ssize_t hint
        H3int* new_ptr
        PyObject* item
        object h
        object it

    if PyList_CheckExact(cells) or PyTuple_CheckExact(cells):
        # Fast path: read items directly from the list/tuple's C array.
        n = len(cells)
        if n == 0:
            return empty_memory_view()

        ptr = <H3int*> h3_malloc(n * sizeof(H3int))
        if ptr == NULL:
            raise MemoryError()
        try:
            for i in range(n):
                if PyList_CheckExact(cells):
                    item = PyList_GET_ITEM(cells, i)
                else:
                    item = PyTuple_GET_ITEM(cells, i)
                ptr[i] = str_to_int(<object>item)
        except:
            h3_free(ptr)
            raise

        return mv_from_ptr(ptr, n)

    it = iter(cells)
    hint = PyObject_LengthHint(cells, 16)
    cap = hint if hint > 0 else 16

    ptr = <H3int*> h3_malloc(cap * sizeof(H3int))
    if ptr == NULL:
        raise MemoryError()

    try:
        for h in it:
            if n == cap:
                cap *= 2
                new_ptr = <H3int*> h3_realloc(ptr, cap * sizeof(H3int))
                if new_ptr == NULL:
                    raise MemoryError()
                ptr = new_ptr
            ptr[n] = str_to_int(h)
            n += 1
    except:
        h3_free(ptr)
        raise

    if n == 0:
        h3_free(ptr)
        return empty_memory_view()

    new_ptr = <H3int*> h3_realloc(ptr, n * sizeof(H3int))
    if new_ptr != NULL:
        ptr = new_ptr

    return mv_from_ptr(ptr, n)


cpdef list mv_to_strs(const H3int[:] mv):
    """Convert a memoryview of H3 integers to a list of hex strings."""
    cdef:
        Py_ssize_t n = mv.shape[0]
        Py_ssize_t i
        list out = []

    for i in range(n):
        out.append(_int_to_str(mv[i]))

    return out


cdef check_cell(H3int h):
    """ Check if valid H3 "cell" (hexagon or pentagon).

    Does not check if a valid H3 edge, for example.

    Since this function is used by multiple interfaces (int or str),
    we want the error message to be informative to the user
    in either case.

    We use the builtin `hex` function instead of `int_to_str` to
    prepend `0x` to indicate that this **integer** representation
    is incorrect, but in a format that is easily compared to
    `str` inputs.
    """
    if isValidCell(h) == 0:
        raise H3CellInvalidError('Integer is not a valid H3 cell: {}'.format(hex(h)))

cdef check_edge(H3int e):
    if isValidDirectedEdge(e) == 0:
        raise H3DirEdgeInvalidError('Integer is not a valid H3 edge: {}'.format(hex(e)))

cdef check_vertex(H3int v):
    if isValidVertex(v) == 0:
        raise H3VertexInvalidError('Integer is not a valid H3 vertex: {}'.format(hex(v)))

cdef check_index(H3int h):
    if isValidIndex(h) == 0:
        raise H3IndexInvalidError('Integer is not a valid H3 index: {}'.format(hex(h)))

cdef check_res(int res):
    if (res < 0) or (res > 15):
        raise H3ResDomainError(res)

cdef check_distance(int k):
    if k < 0:
        raise H3DomainError(
            'Grid distances must be nonnegative. Received: {}'.format(k)
        )
