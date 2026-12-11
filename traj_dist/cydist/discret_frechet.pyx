STUFF = "Hi"

#cython: boundscheck=False
#cython: wraparound=False

from .eucl_kernels import pair_discret_frechet


###########################
#### DISCRET FRECHET ######
###########################

def c_discret_frechet(t0, t1):
    """
    Usage
    -----
    The Discrete Frechet distance between trajectory t0 and t1.

    Coordinates may be float64, float32, int32 or int64; they are converted
    to float64 internally once per trajectory.

    Parameters
    ----------
    param t0 : len(t0)x2 numpy_array
    param t1 : len(t1)x2 numpy_array

    Returns
    -------
    dfr : float
          The Discrete Frechet distance between trajectory t0 and t1
    """
    return pair_discret_frechet(t0, t1)
