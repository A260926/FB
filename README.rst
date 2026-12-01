PolyVox - The voxel management and manipulation library
=======================================================
.. attention ::
	This system is no longer under active development. For more details please see this blog post: http://www.volumesoffun.com/wrapping-up-polyvox-development-to-focus-on-cubiquity-2/

PolyVox is the core technology which lies behind our games. It is a fast, lightweight C++ library for the storage and processing of volumetric (voxel-based) environments. It has applications in both games and medical/scientific visualisation, and is released under the terms of the `MIT license <https://www.tldrlegal.com/l/mit>`_.

PolyVox is a relatively low-level library, and you will need experience in C++ and computer graphics/shaders to use it effectively. It is designed to be easily integrated into existing applications and is independent of your chosen graphics API. For more details please see `this page <http://www.volumesoffun.com/polyvox-about/>`_ on our website.

PagedVolume snapshots
=====================

``PagedVolume<VoxelType>::snapshot(Region)`` returns an immutable
``PagedVolumeReadView<VoxelType>``. It captures the voxels inside the closed
(inclusive) ``Region`` as they were when the call completed. The view is
copyable and movable, and it implements the volume protocol used by
``extractCubicMesh`` and ``extractCubicMeshCustom`` (``VoxelType``,
``getVoxel``, a nested ``Sampler`` with six movement directions and the 27
neighbourhood ``peekVoxel...`` calls).

Example::

    PagedVolume<uint8_t> volume(&pager, 256 * 1024 * 1024, 32);
    // ... build and edit the scene on the scene thread ...

    // Capture the extraction region plus the 1-voxel neighbourhood the extractor peeks at.
    Region captureRegion = extractionRegion;
    captureRegion.grow(1);
    PagedVolumeReadView<uint8_t> view = volume.snapshot(captureRegion);

    // Ship the view to a worker thread. The scene thread may keep editing the volume.
    std::thread worker([&view]()
    {
        PagedVolumeReadView<uint8_t>::Sampler sampler(&view);
        sampler.setPosition(0, 0, 0);
        // ... extraction, sampling ...
    });

Interface and regions
--------------------

* ``snapshot()`` runs on the scene thread and is serialised with every other
  operation on that ``PagedVolume``. ``Pager::pageIn``/``pageOut`` callbacks
  also happen only on the scene thread.
* The captured ``Region`` (available as ``view.getCapturedRegion()``, with
  ``getEnclosingRegion()`` as an alias) is the view's own read boundary.
  ``getVoxel`` and any sampler peek which requests a position outside it throw
  ``std::out_of_range``. The view never falls back to the original volume and
  never asks the Pager for data.
* The extraction Region and the capture Region are independent. The caller must
  capture the extraction Region *and* the neighbourhood the extractor reads
  (one voxel in each direction for the cubic extractor). Extraction then keeps
  its own Region for face ownership and for the mesh offset
  (``Mesh::getOffset() == extractionRegion.getLowerCorner()``).
* Negative coordinates and movement across Morton chunk boundaries behave the
  same as for the original volume.

Threading and lifetime
----------------------

* After ``snapshot()`` returns, any number of threads may read the view at the
  same time, each with its own ``Sampler``, while the scene thread keeps
  writing to, prefetching, flushing and even destroying the original volume.
* A view is self-contained. Destroying the ``PagedVolume`` and its ``Pager``
  does not invalidate a view, and writing new voxel values does not change the
  captured ones.
* A ``Sampler`` holds a pointer to one particular ``PagedVolumeReadView``
  object. It may be copied (each copy keeps its own coordinate), but a
  ``Sampler`` must not outlive the view object it was constructed from. Copying
  or moving a view creates a new object; existing samplers keep pointing at the
  original.

Memory and copy-on-write
------------------------

* Taking a snapshot of already-resident chunks only records a block directory
  and shares ownership of the existing voxel blocks; it does not copy voxel
  elements. A block is copied the first time the volume writes to a version
  which a view still shares, and repeated writes to that version do not copy it
  again. Overlapping views therefore share their common block version, while
  views captured at different times see their own historical values.
* Historical blocks held by views are not part of the volume's resident-cache
  budget and do not pin the original block against eviction: the normal
  resident-chunk LRU still evicts chunks, and the view keeps its old values.
  A view which covers more blocks than the cache budget is still captured
  completely, by loading the needed chunks one at a time during the capture.
* Capturing a large region can therefore cost additional memory beyond the
  configured cache budget, equal to the historical block versions the view
  keeps alive. It is the caller's responsibility to release views promptly, to
  avoid capturing more history than necessary, and to keep the number of live
  views bounded.
* Historical blocks are never written back to the Pager. ``flushAll`` still
  pages out the current dirty blocks before returning and then clears
  residency; releasing the last view, including on a worker thread, performs no
  Pager callback.

The regular (non-snapshot) ``PagedVolume::Sampler`` keeps its documented
lifetime only while its current chunk stays resident. If copy-on-write detaches
the chunk's block to a new address, the sampler re-resolves and reads the
volume's new value; it still does not survive ``flushAll()`` or eviction.
