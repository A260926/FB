from numpy import ascontiguousarray, broadcast_arrays
from . import vallado_cpp

def _prepare_dates(jd, fr):
    jd, fr = broadcast_arrays(jd, fr)
    jd = ascontiguousarray(jd, dtype='float64')
    fr = ascontiguousarray(fr, dtype='float64')
    return jd, fr

class Satrec(vallado_cpp.Satrec):
    """High-speed computation of satellite positions and velocities."""

    __slots__ = ()

    def sgp4_array(self, jd, fr):
        """Compute positions and velocities for the times in a NumPy array.

        Given NumPy arrays ``jd`` and ``fr`` of the same length that
        supply the whole part and the fractional part of one or more
        Julian dates, return a tuple ``(e, r, v)`` of three vectors:

        * ``e``: nonzero for any dates that produced errors, 0 otherwise.
        * ``r``: position vectors in kilometers.
        * ``v``: velocity vectors in kilometers per second.

        """
        jd, fr = _prepare_dates(jd, fr)

        eshape = jd.shape
        fshape = eshape[0], 3

        array = type(jd)
        e = array(eshape, 'uint8')
        r = array(fshape, 'float64')
        v = array(fshape, 'float64')
        self._sgp4(jd, fr, e, r, v)
        return e, r, v

class SatrecArray(vallado_cpp.SatrecArray):
    """High-speed satellite array for computing positions and velocities."""

    __slots__ = ()

    def sgp4(self, jd, fr):
        """Compute positions and velocities for the satellites in this array.

        Given NumPy scalars or arrays ``jd`` and ``fr`` supplying the
        whole part and the fractional part of one or more Julian dates,
        return a tuple ``(e, r, v)`` of three vectors:

        * ``e``: nonzero for any dates that produced errors, 0 otherwise.
        * ``r``: position vectors in kilometers.
        * ``v``: velocity vectors in kilometers per second.

        The first dimension of each output vector has the same length as
        this satellite array, the second dimension the same length as
        the input date arrays, and the third dimension has length 3.

        """
        jd, fr = _prepare_dates(jd, fr)

        ilength = len(self)
        jlength, = jd.shape

        array = type(jd)
        # The C routine writes satellite-major (i, j) ordering directly
        # into these buffers, so we can allocate them in their final
        # shape and skip the transposes and full copies that would
        # otherwise double the memory beyond the returned arrays.
        e = array((ilength, jlength), 'uint8')
        r = array((ilength, jlength, 3), 'float64')
        v = array((ilength, jlength, 3), 'float64')
        self._sgp4(jd, fr, e, r, v)
        return e, r, v
