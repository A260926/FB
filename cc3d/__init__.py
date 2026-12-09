from __future__ import annotations

import typing
from typing import Literal, Union, overload, TYPE_CHECKING, cast

from . import fastcc3d
from .fastcc3d import (
  DimensionError,
  connected_components,
  statistics,
  each,
  contacts,
  region_graph,
  voxel_connectivity_graph,
  color_connectivity_graph,
  estimate_provisional_labels,
)

import numpy as np
from numpy.typing import DTypeLike, NDArray

if TYPE_CHECKING:
  from crackle import CrackleArray  # type: ignore[import-untyped]

@overload
def dust(
  img:NDArray[typing.Any], 
  threshold:Union[int,float,tuple[int,int],tuple[float,float],list[int],list[float]], 
  connectivity:Literal[4,6,8,18,26] = 26,
  in_place:bool = False,
  binary_image:bool = False,
  precomputed_ccl:bool = False,
  invert:bool = False,
  *,
  return_N:Literal[False] = False,
) -> NDArray[typing.Any]: ...
@overload
def dust(
  img:NDArray[typing.Any], 
  threshold:Union[int,float,tuple[int,int],tuple[float,float],list[int],list[float]], 
  connectivity:Literal[4,6,8,18,26],
  in_place:bool,
  binary_image:bool,
  precomputed_ccl:bool,
  invert:bool,
  return_N:Literal[False] = False,
) -> NDArray[typing.Any]: ...
@overload
def dust(
  img:NDArray[typing.Any], 
  threshold:Union[int,float,tuple[int,int],tuple[float,float],list[int],list[float]], 
  connectivity:Literal[4,6,8,18,26] = 26,
  in_place:bool = False,
  binary_image:bool = False,
  precomputed_ccl:bool = False,
  invert:bool = False,
  *,
  return_N:Literal[True],
) -> tuple[NDArray[typing.Any],int]: ...
@overload
def dust(
  img:NDArray[typing.Any], 
  threshold:Union[int,float,tuple[int,int],tuple[float,float],list[int],list[float]], 
  connectivity:Literal[4,6,8,18,26],
  in_place:bool,
  binary_image:bool,
  precomputed_ccl:bool,
  invert:bool,
  return_N:Literal[True],
) -> tuple[NDArray[typing.Any],int]: ...
# Number of voxels processed per slab when applying the dust mask.
# The only sizable per-slab allocation is a boolean removal array, so
# bounding the slab keeps peak memory independent of the component
# count while staying large enough that the per-slab numpy call
# overhead is tiny.
_DUST_SLAB_VOXELS = 1 << 22

def _voxel_counts(
  cc_labels:NDArray[typing.Any], N:int
) -> NDArray[np.integer]:
  # bincount is a single tight C pass and allocates just the count
  # table, whereas statistics() also builds bounding boxes and
  # centroids that dust does not need. uint64 label images and
  # non-contiguous views (only reachable via precomputed_ccl) would
  # force an oversized allocation or a flattening copy here, so keep
  # statistics() as the conservative fallback for those rare cases.
  if cc_labels.size == 0:
    return np.zeros(N + 1, dtype=np.uint32)
  contiguous = (
    cc_labels.flags.c_contiguous or cc_labels.flags.f_contiguous
  )
  if (
    not contiguous
    or cc_labels.dtype == np.uint64
    or not np.issubdtype(cc_labels.dtype, np.integer)
  ):
    stats = statistics(cc_labels, no_slice_conversion=True)
    return stats["voxel_counts"]
  # order='K' flattens in memory order, which is a view for both C and
  # F contiguous arrays (a default ravel() would copy the F case).
  return np.bincount(
    np.reshape(cc_labels, -1, order="K"), minlength=N + 1
  )

def _zero_masked_voxels(
  img:NDArray[typing.Any],
  cc_labels:NDArray[typing.Any],
  remove_flag:NDArray[np.bool_],
) -> None:
  # Walk axis-0 slabs so every slice is a view even when the image is
  # Fortran ordered or a non-contiguous strided view. putmask writes
  # through the boolean slab in place, so the only sizable temporary
  # is the slab-sized boolean array (never a full volume index list).
  voxels = int(cc_labels.size)
  if voxels == 0:
    return

  trailing = 1
  for dim in cc_labels.shape[1:]:
    trailing *= int(dim)
  slab_rows = max(1, _DUST_SLAB_VOXELS // trailing)

  for start in range(0, cc_labels.shape[0], slab_rows):
    end = min(start + slab_rows, cc_labels.shape[0])
    label_slab = cc_labels[start:end]
    remove = remove_flag[label_slab]
    np.putmask(img[start:end], remove, 0)

def dust(
  img:NDArray[typing.Any],
  threshold:Union[int,float,tuple[int,int],tuple[float,float],list[int],list[float]],
  connectivity:Literal[4,6,8,18,26] = 26,
  in_place:bool = False,
  binary_image:bool = False,
  precomputed_ccl:bool = False,
  invert:bool = False,
  return_N:bool = False,
) -> Union[NDArray[typing.Any],tuple[NDArray[typing.Any],int]]:
  """Remove from the input image connected components smaller than threshold ("dust").

  The name of the function can be read as a verb "to dust" the image.

  Args:
    img: A 2D or 3D image.
    threshold:
      (int) discard components smaller than this in voxels
      (tuple/list) discard components outside this range [lower, upper)
    connectivity: A cc3d connectivity to use.
    in_place: Whether to modify the input image or perform dust.
    precomputed_ccl: For performance, avoid computing a CCL
      pass since the input is already a CCL output from this
      library.
    invert: Switch the threshold direction. For scalar input,
      this means less than converts to greater than or equal to,
      for ranged input, switch from between to outside of range.

  Returns:
    The dusted image.
  """
  orig_dtype = img.dtype
  img = _view_as_unsigned(img)

  if not in_place:
    img = np.copy(img)

  if precomputed_ccl:
    cc_labels = img
    N = int(np.max(cc_labels))
  else:
    cc_labels, N = connected_components(
      img, connectivity=connectivity,
      return_N=True, binary_image=bool(binary_image),
    )

  mask_sizes = _voxel_counts(cc_labels, N)

  if isinstance(threshold, (tuple, list)):
    keep_flag = (mask_sizes >= threshold[0]) & (mask_sizes < threshold[1])
  else:
    keep_flag = mask_sizes >= threshold

  if invert:
    keep_flag = ~keep_flag

  # Background (label 0) is never counted as a surviving component
  # and is never written to.
  keep_flag[0] = False
  del mask_sizes

  # With dense CCL labels every index 1..N exists, so this is the
  # number of components left in the image. It also matches the
  # historical count when precomputed_ccl inputs contain label gaps.
  dust_N = int(np.count_nonzero(keep_flag))

  if dust_N == N:
    # Every foreground component survives: nothing to write, so skip
    # the slab scan and hand the image back (already a fresh copy when
    # in_place is False).
    img = img.view(orig_dtype)
    if return_N:
      return (img, dust_N)
    return img

  if not np.any(keep_flag):
    # Everything (foreground) goes: a single memset is cheaper than
    # slab-wise fancy indexing, and this also covers empty images.
    img.fill(0)
  else:
    remove_flag = ~keep_flag
    remove_flag[0] = False
    _zero_masked_voxels(img, cc_labels, remove_flag)

  img = img.view(orig_dtype)

  if return_N:
    return (img, dust_N)
  return img

@overload
def largest_k(
  img:NDArray[typing.Any],
  k:int,
  connectivity:Literal[4,6,8,18,26] = 26,
  delta:Union[int,float] = 0,
  *,
  return_N:Literal[False] = False,
  binary_image:bool = False,
  precomputed_ccl:bool = False,
) -> NDArray[Union[np.bool_,np.uint16,np.uint32,np.uint64]]: ...
@overload
def largest_k(
  img:NDArray[typing.Any],
  k:int,
  connectivity:Literal[4,6,8,18,26],
  delta:Union[int,float],
  return_N:Literal[False] = False,
  binary_image:bool = False,
  precomputed_ccl:bool = False,
) -> NDArray[Union[np.bool_,np.uint16,np.uint32,np.uint64]]: ...
@overload
def largest_k(
  img:NDArray[typing.Any],
  k:int,
  connectivity:Literal[4,6,8,18,26] = 26,
  delta:Union[int,float] = 0,
  *,
  return_N:Literal[True],
  binary_image:bool = False,
  precomputed_ccl:bool = False,
) -> tuple[NDArray[Union[np.bool_,np.uint16,np.uint32,np.uint64]], int]: ...
@overload
def largest_k(
  img:NDArray[typing.Any],
  k:int,
  connectivity:Literal[4,6,8,18,26],
  delta:Union[int,float],
  return_N:Literal[True],
  binary_image:bool = False,
  precomputed_ccl:bool = False,
) -> tuple[NDArray[Union[np.bool_,np.uint16,np.uint32,np.uint64]], int]: ...
def largest_k(
  img:NDArray[typing.Any],
  k:int,
  connectivity:Literal[4,6,8,18,26] = 26,
  delta:Union[int,float] = 0,
  return_N:bool = False,
  binary_image:bool = False,
  precomputed_ccl:bool = False,
) -> Union[NDArray[Union[np.bool_,np.uint16,np.uint32,np.uint64]],tuple[NDArray[Union[np.bool_,np.uint16,np.uint32,np.uint64]], int]]:
  """Returns the k largest connected components in the image.

  NOTE:
    Performance may increase if you have the `fastremap`
    library installed. This may also change the numbering
    of the output.

  Args:
    k: The number of components to return (>= 0).
    connectivity: 
      (2d) 4 [edges], 8 [edges + corners] 
      (3d) 6 [faces], 18 [faces + edges], or 26 [faces + edges + corners]
    delta: If using a continuous image, the allowed difference
      in adjacent voxel values.
    return_N: Change return value to (image, N).
    binary_image: Treat the input image as a binary image.
    precomputed_ccl: For performance, avoid computing a CCL pass since the input
      is already a CCL output from this library.
  """
  assert k >= 0

  order: Literal["C", "F"] = "C" if img.flags.c_contiguous else "F"

  if k == 0:
    return np.zeros(img.shape, dtype=np.uint16, order=order)
  
  if precomputed_ccl:
    cc_labels = np.copy(img, order="F")
    N = np.max(cc_labels)
  else:
    cc_labels, N = connected_components(
      img, connectivity=connectivity, 
      return_N=True, delta=delta,
      binary_image=bool(binary_image),
    )

  if N <= k:
    if return_N:
      return cc_labels, N
    return cc_labels

  cts = statistics(cc_labels, no_slice_conversion=True)["voxel_counts"]  
  
  if k == 1:
    cc_out = (cc_labels == (np.argmax(cts[1:]) + 1))
    if return_N:
      return cc_out, 1
    return cc_out
  
  preserve = np.argpartition(cts[1:], len(cts) - k - 1)[-k:]
  preserve += 1
  preserve_sorted = sorted(preserve, key=lambda label: cts[label])
  preserve_list = list(map(int, preserve_sorted))

  try:
    import fastremap  # type: ignore[import-not-found]
    cc_out = fastremap.mask_except(cc_labels, preserve_list, in_place=True)
    cc_out, _ = fastremap.renumber(cc_out, in_place=True)
  except ImportError:
    shape, dtype = cc_labels.shape, cc_labels.dtype
    rns = fastcc3d.runs(cc_labels)

    cc_order: Literal["C", "F"] = "C" if cc_labels.flags.c_contiguous else "F"
    del cc_labels
    
    cc_out = np.zeros(shape, dtype=dtype, order=cc_order)
    for i, label in enumerate(preserve_list):
      fastcc3d.draw(i+1, rns[label], cc_out)
  
  if return_N:
    return cc_out, len(preserve_list)
  return cc_out

def _view_as_unsigned(img:NDArray[typing.Any]) -> NDArray[np.unsignedinteger]:
  if np.issubdtype(img.dtype, np.unsignedinteger) or img.dtype == bool:
    return img
  elif img.dtype == np.int8:
    return img.view(np.uint8)
  elif img.dtype == np.int16:
    return img.view(np.uint16)
  elif img.dtype == np.int32:
    return img.view(np.uint32)
  elif img.dtype == np.int64:
    return img.view(np.uint64)

  return img


class DisjointSet:
  def __init__(self):
    self.data = {} 
  def makeset(self, x):
    self.data[x] = x
    return x
  def find(self, x):
    if not x in self.data:
      return None
    i = self.data[x]
    while i != self.data[i]:
      self.data[i] = self.data[self.data[i]]
      i = self.data[i]
    return i
  def union(self, x, y):
    i = self.find(x)
    j = self.find(y)
    if i is None:
      i = self.makeset(x)
    if j is None:
      j = self.makeset(y)

    if i < j:
      self.data[j] = i
    else:
      self.data[i] = j

@overload
def connected_components_stack(
  stacked_images:typing.Iterable[NDArray[typing.Any]], 
  connectivity:Literal[6,26] = 26,
  *,
  return_N:Literal[False] = False,
  binary_image:bool = False,
) -> CrackleArray: ...
@overload
def connected_components_stack(
  stacked_images:typing.Iterable[NDArray[typing.Any]], 
  connectivity:Literal[6,26] = 26,
  return_N:Literal[False] = False,
  binary_image:bool = False,
) -> CrackleArray: ...
@overload
def connected_components_stack(
  stacked_images:typing.Iterable[NDArray[typing.Any]], 
  connectivity:Literal[6,26] = 26,
  *,
  return_N:Literal[True],
  binary_image:bool = False,
) -> tuple[CrackleArray,int]: ...
@overload
def connected_components_stack(
  stacked_images:typing.Iterable[NDArray[typing.Any]], 
  connectivity:Literal[6,26],
  return_N:Literal[True],
  binary_image:bool = False,
) -> tuple[CrackleArray,int]: ...
def connected_components_stack(
  stacked_images:typing.Iterable[NDArray[typing.Any]], 
  connectivity:Literal[6,26] = 26,
  return_N:bool = False,
  binary_image:bool = False,
) -> Union[CrackleArray,tuple[CrackleArray,int]]:
  """This is for performing connected component labeling on an array larger than RAM.

  stacked_images is a sequence of 3D images that are of equal
  width and height (x, y) and arbitrary depth (z). For example,
  you might define a generator that produces a tenth of your
  data at a time. The data must be sequenced in z order from
  `z = 0` to `z = depth - 1`.

  Each 3D image will have CCL run on it and then compressed
  into crackle format (https://github.com/seung-lab/crackle)
  which is highly compressed but still usable and randomly
  accessible by z-slice. 

  The bottom previous slice and top current
  slice will be analyzed to produce a merged image.

  The final output will be a CrackleArray. You
  can access parts of the image using standard array
  operations, write the array data to disk using `arr.binary`
  or fully decompressing the array using `arr.decompress()`
  to obtain a numpy array (but presumably this will blow
  out your RAM since the image is so big).

  Args:
    stacked_images: A sequence of images to process.
    connectivity: (2d) 6 [faces], 26 [faces + edges + corners]
    return_N: Change return value to (CrackleArray, N).
    binary_image: Treat the input images as binary images.

  Returns:
    A CrackleArray containing the connected components
    of the input images and optionally the number of
    connected components in the image.
  """
  try:
    import crackle
    import fastremap
  except ImportError:
    print("You need to pip install connected-components-3d[stack]")
    raise

  full_binary = None

  if connectivity not in (6,26):
    raise ValueError(f"Connectivity must be 6 or 26. Got: {connectivity}")

  offset = 0

  for image in stacked_images:
    cc_labels, N = connected_components(
      image, connectivity=connectivity,
      return_N=True, out_dtype=np.uint64,
      binary_image=bool(binary_image),
    )
    # np.add(cc_labels, offset, out=cc_labels, where=(cc_labels != 0))
    fastcc3d.offset_foreground(
      cast(NDArray[np.uint64], cc_labels),
      offset
    )
    offset += N
    binary = crackle.compress(cc_labels)

    if full_binary is None:
      full_binary = binary
      bottom_cc_img = image[:,:,-1]
      bottom_cc_labels = cc_labels[:,:,-1]
      continue

    top_cc_labels = cc_labels[:,:,0]

    equivalences = DisjointSet()

    buniq = fastremap.unique(bottom_cc_labels)
    tuniq = fastremap.unique(top_cc_labels)

    for u in buniq:
      equivalences.makeset(u)
    for u in tuniq:
      equivalences.makeset(u)

    if connectivity == 6:
      mask = (
        (bottom_cc_labels != 0)
        & (top_cc_labels != 0)
      )
      if binary_image:
        mask &= bottom_cc_img  > 0
        mask &= image[:, :, 0] > 0
      else:
        mask &= (bottom_cc_img == image[:, :, 0])

      mask = mask.reshape([mask.size], order="F")
      bottom_labels = bottom_cc_labels.reshape([bottom_cc_labels.size], order="F")
      top_labels = top_cc_labels.reshape([top_cc_labels.size], order="F")

      bottom_labels = bottom_labels[mask]
      top_labels = top_labels[mask]

      del mask
      edges = np.column_stack((bottom_labels, top_labels))
      del bottom_labels
      del top_labels

      edges = fastremap.unique(edges, sorted=False, axis=0)

      for b, t in edges:
        equivalences.union(b, t)
      del edges
    else:
      for y in range(image.shape[1]):
        for x in range(image.shape[0]):
          if bottom_cc_labels[x,y] == 0:
            continue

          if ((not binary_image and bottom_cc_img[x,y] == image[x,y,0])
                or (binary_image and bottom_cc_img[x,y] and image[x,y,0])):

            equivalences.union(
              bottom_cc_labels[x,y], top_cc_labels[x,y]
            )
            continue

          for y0 in range(max(y - 1, 0), min(y + 1, image.shape[1] - 1) + 1):
            for x0 in range(max(x - 1, 0), min(x + 1, image.shape[0] - 1) + 1):
              if top_cc_labels[x0,y0] == 0:
                continue
              
              if ((not binary_image and bottom_cc_img[x,y] == image[x0,y0,0])
                  or (binary_image and bottom_cc_img[x,y] and image[x0,y0,0])):

                equivalences.union(
                  bottom_cc_labels[x,y], top_cc_labels[x0,y0]
                )
    
    relabel = {}
    for u in buniq:
      relabel[int(u)] = int(equivalences.find(u))
    for u in tuniq:
      relabel[int(u)] = int(equivalences.find(u))

    full_binary = crackle.zstack([
      full_binary,
      binary,
    ])
    full_binary = crackle.remap(full_binary, relabel, preserve_missing_labels=True)

    bottom_cc_img = image[:,:,-1]
    bottom_cc_labels = cc_labels[:,:,-1]
    bottom_cc_labels = fastremap.remap(bottom_cc_labels, relabel, preserve_missing_labels=True)

  if crackle.contains(full_binary, 0):
    start = 0
  else:
    start = 1

  full_binary, mapping = crackle.renumber(full_binary, start=start)
  arr = crackle.CrackleArray(full_binary).refit()

  N = arr.num_labels()
  if start == 0:
    N -= 1

  if return_N:
    return arr, N
  else:
    return arr

__all__ = [
  "DimensionError",
  "color_connectivity_graph",
  "connected_components",
  "connected_components_stack",
  "contacts",
  "dust",
  "each",
  "estimate_provisional_labels",
  "largest_k",
  "region_graph",
  "statistics",
  "voxel_connectivity_graph",
]
