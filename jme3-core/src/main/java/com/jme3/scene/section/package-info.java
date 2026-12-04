/*
 * Copyright (c) 2025 jMonkeyEngine
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 * * Redistributions of source code must retain the above copyright
 *   notice, this list of conditions and the following disclaimer.
 *
 * * Redistributions in binary form must reproduce the above copyright
 *   notice, this list of conditions and the following disclaimer in the
 *   documentation and/or other materials provided with the distribution.
 *
 * * Neither the name of 'jMonkeyEngine' nor the names of its contributors
 *   may be used to endorse or promote products derived from this software
 *   without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED
 * TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
 * LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
 * NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

/**
 * Fixed-normal swept sectioning of closed triangle manifolds.
 *
 * <p>The entry point is
 * {@link com.jme3.scene.section.SweptSectionNode SweptSectionNode}: construct
 * it with a source {@link com.jme3.scene.Geometry}, a sweep normal and an
 * offset in that normal's units, and a cap
 * {@link com.jme3.material.Material}.  The node publishes two permanently
 * identified geometries: {@code getSurfaceGeometry()} (the clipped source front
 * with the source material) and {@code getCapGeometry()} (the hole-aware
 * constrained-Delaunay cap with the cap material, its normals facing the
 * culled {@code +normal} side).
 *
 * <p><b>Sweep direction:</b> the kept half-space is
 * {@code normal &middot; worldPosition &lt;= offset}; calling
 * {@code advanceTo(offset)} with increasing offsets moves the plane along
 * {@code +normal}.  Normal and offset are normalized together; later offsets
 * keep the constructor normal's units, and
 * {@link com.jme3.scene.section.KineticCap#getCurrentOffset()} returns the
 * offset in unit-normal units.
 *
 * <p><b>Input limits:</b> welded-index, outward-oriented, non-self-intersecting
 * closed triangle 2-manifolds with optional handles, holes (oppositely wound
 * inner shells) and mutually non-touching shells; positive-determinant finite
 * fixed source world transform; distinct vertex heights along the normal;
 * requested offsets avoid source vertices.  No bones, morph, LOD or extra
 * vertex attributes.
 *
 * <p><b>Reset:</b> {@code SweptSectionNode.reset(double)} performs a full
 * rebuild at a new starting offset (possibly backward) while keeping the
 * node, the two Geometry/Mesh objects and the {@link KineticCap} identity.
 * {@code advanceTo} never rebuilds the whole cap: it consumes height events
 * and moving incircle certificates locally.
 */
package com.jme3.scene.section;
