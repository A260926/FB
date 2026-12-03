/**
 * SurfaceNets in JavaScript
 *
 * Written by Mikola Lysenko (C) 2012
 *
 * MIT License
 *
 * Based on: S.F. Gibson, "Constrained Elastic Surface Nets". (1998) MERL Tech Report.
 */
"use strict";

//Precompute edge table, like Paul Bourke does.
// This saves a bit of time when computing the centroid of each boundary cell
var cube_edges = new Int32Array(24)
  , edge_table = new Int32Array(256);
(function() {

  //Initialize the cube_edges table
  // This is just the vertex number of each cube
  var k = 0;
  for(var i=0; i<8; ++i) {
    for(var j=1; j<=4; j<<=1) {
      var p = i^j;
      if(i <= p) {
        cube_edges[k++] = i;
        cube_edges[k++] = p;
      }
    }
  }

  //Initialize the intersection table.
  //  This is a 2^(cube configuration) ->  2^(edge configuration) map
  //  There is one entry for each possible cube configuration, and the output is a 12-bit vector enumerating all edges crossing the 0-level.
  for(var i=0; i<256; ++i) {
    var em = 0;
    for(var j=0; j<24; j+=2) {
      var a = !!(i & (1<<cube_edges[j]))
        , b = !!(i & (1<<cube_edges[j+1]));
      em |= a !== b ? (1 << (j >> 1)) : 0;
    }
    edge_table[i] = em;
  }
})();

//Internal buffer, this may get resized at run time
var buffer = new Array(4096);
(function() {
  for(var i=0; i<buffer.length; ++i) {
    buffer[i] = 0;
  }
})();

// Tunables for the optional geometric relaxation pass.
// All thresholds are deliberately conservative; the pass is opt-in.
// RELAX_MIN_STEP can be overridden through the environment solely so tests
// can exercise the step-floor / freeze / abandon paths deterministically.
var RELAX_DEFAULT_ITERATIONS = 4
  , RELAX_DEFAULT_STEP       = 0.5
  , RELAX_MIN_STEP           = (typeof process !== "undefined" && process.env
                                && +process.env.RELAX_MIN_STEP > 0)
                               ? +process.env.RELAX_MIN_STEP : 1e-5
  , RELAX_GRAD_EPS2          = 1e-20   // |grad w.r.t. cell-local coords|^2 ~ 0
  , RELAX_AREA_EPS2          = 1e-20   // |face normal|^2 below this counts as zero area
  , RELAX_RESID_TOL          = 1e-12;  // numerical slack for the non-increase rule

exports.surfaceNets = function(dims, potential, bounds, options) {
  if(!bounds) {
    bounds = [[0,0,0],dims];
  }

  // Optional geometric relaxation (off unless explicitly requested, so the
  // default output is byte-for-byte the same as the plain surface nets).
  var relaxEnabled    = !!(options && options.relax)
    , relaxIterations = RELAX_DEFAULT_ITERATIONS
    , relaxStep       = RELAX_DEFAULT_STEP;
  if(options && options.relaxIterations !== undefined) {
    relaxIterations = Math.max(0, options.relaxIterations | 0);
  }
  if(options && options.relaxStep !== undefined) {
    relaxStep = +options.relaxStep;
    if(!(relaxStep > 0) || !isFinite(relaxStep)) {
      relaxStep = RELAX_DEFAULT_STEP;
    } else if(relaxStep > 1) {
      relaxStep = 1;
    }
  }
  // For every vertex we keep the cell that spawned it: integer cell index
  // and the 8 corner scalars, needed for trilinear projection/clamping.
  // Two parallel arrays so the scalar table can be passed to trilinear()
  // directly without the cell indices getting in the way.
  var cellIdx     = relaxEnabled ? [] : null
    , cellCorners = relaxEnabled ? [] : null;
  
  var scale     = [0,0,0];
  var shift     = [0,0,0];
  for(var i=0; i<3; ++i) {
    scale[i] = (bounds[1][i] - bounds[0][i]) / dims[i];
    shift[i] = bounds[0][i];
  }
  
  var vertices = []
    , faces = []
    , n = 0
    , x = [0, 0, 0]
    , R = [1, (dims[0]+1), (dims[0]+1)*(dims[1]+1)]
    , grid = [0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0]
    , buf_no = 1;
  
   
  //Resize buffer if necessary 
  if(R[2] * 2 > buffer.length) {
    var ol = buffer.length;
    buffer.length = R[2] * 2;
    while(ol < buffer.length) {
      buffer[ol++] = 0;
    }
  }
  
  //March over the voxel grid
  for(x[2]=0; x[2]<dims[2]-1; ++x[2], n+=dims[0], buf_no ^= 1, R[2]=-R[2]) {
  
    //m is the pointer into the buffer we are going to use.  
    //This is slightly obtuse because javascript does not have good support for packed data structures, so we must use typed arrays :(
    //The contents of the buffer will be the indices of the vertices on the previous x/y slice of the volume
    var m = 1 + (dims[0]+1) * (1 + buf_no * (dims[1]+1));
    
    for(x[1]=0; x[1]<dims[1]-1; ++x[1], ++n, m+=2)
    for(x[0]=0; x[0]<dims[0]-1; ++x[0], ++n, ++m) {
    
      //Read in 8 field values around this vertex and store them in an array
      //Also calculate 8-bit mask, like in marching cubes, so we can speed up sign checks later
      var mask = 0, g = 0;
      for(var k=0; k<2; ++k)
      for(var j=0; j<2; ++j)      
      for(var i=0; i<2; ++i, ++g) {
        var p = potential(
          scale[0]*(x[0]+i)+shift[0],
          scale[1]*(x[1]+j)+shift[1],
          scale[2]*(x[2]+k)+shift[2]);
        grid[g] = p;
        mask |= (p < 0) ? (1<<g) : 0;
      }
      
      //Check for early termination if cell does not intersect boundary
      if(mask === 0 || mask === 0xff) {
        continue;
      }
      
      //Sum up edge intersections
      var edge_mask = edge_table[mask]
        , v = [0.0,0.0,0.0]
        , e_count = 0;
        
      //For every edge of the cube...
      for(var i=0; i<12; ++i) {
      
        //Use edge mask to check if it is crossed
        if(!(edge_mask & (1<<i))) {
          continue;
        }
        
        //If it did, increment number of edge crossings
        ++e_count;
        
        //Now find the point of intersection
        var e0 = cube_edges[ i<<1 ]       //Unpack vertices
          , e1 = cube_edges[(i<<1)+1]
          , g0 = grid[e0]                 //Unpack grid values
          , g1 = grid[e1]
          , t  = g0 - g1;                 //Compute point of intersection
        if(Math.abs(t) > 1e-6) {
          t = g0 / t;
        } else {
          continue;
        }
        
        //Interpolate vertices and add up intersections (this can be done without multiplying)
        for(var j=0, k=1; j<3; ++j, k<<=1) {
          var a = e0 & k
            , b = e1 & k;
          if(a !== b) {
            v[j] += a ? 1.0 - t : t;
          } else {
            v[j] += a ? 1.0 : 0;
          }
        }
      }
      
      //Now we just average the edge intersections and add them to coordinate
      var s = 1.0 / e_count;
      for(var i=0; i<3; ++i) {
        v[i] = scale[i] * (x[i] + s * v[i]) + shift[i];
      }
      
      //Add vertex to buffer, store pointer to vertex index in buffer
      buffer[m] = vertices.length;
      vertices.push(v);
      if(relaxEnabled) {
        // Remember the owning cell index and its 8 corner scalars. grid is
        // reused per cell, so the scalars must be copied out.
        cellIdx.push([x[0], x[1], x[2]]);
        cellCorners.push([
          grid[0], grid[1], grid[2], grid[3],
          grid[4], grid[5], grid[6], grid[7]]);
      }
      
      //Now we need to add faces together, to do this we just loop over 3 basis components
      for(var i=0; i<3; ++i) {
        //The first three entries of the edge_mask count the crossings along the edge
        if(!(edge_mask & (1<<i)) ) {
          continue;
        }
        
        // i = axes we are point along.  iu, iv = orthogonal axes
        var iu = (i+1)%3
          , iv = (i+2)%3;
          
        //If we are on a boundary, skip it
        if(x[iu] === 0 || x[iv] === 0) {
          continue;
        }
        
        //Otherwise, look up adjacent edges in buffer
        var du = R[iu]
          , dv = R[iv];
        
        //Remember to flip orientation depending on the sign of the corner.
        if(mask & 1) {
          faces.push([buffer[m],    buffer[m-du],    buffer[m-dv]]);
          faces.push([buffer[m-dv], buffer[m-du],    buffer[m-du-dv]]);
        } else {
          faces.push([buffer[m],    buffer[m-dv],    buffer[m-du]]);
          faces.push([buffer[m-du], buffer[m-dv],    buffer[m-du-dv]]);
        }
      }
    }
  }
  
  if(relaxEnabled) {
    relaxVertices(dims, scale, shift, vertices, faces, cellIdx, cellCorners,
                  relaxIterations, relaxStep);
  }

  //All done!  Return the result
  var result = { positions: vertices, cells: faces };
  if(relaxEnabled) {
    // Opt-in diagnostic only: the owning cell index of each vertex, so callers
    // can independently verify that relaxation kept every vertex in its cell.
    // The default return shape (positions/cells) is unchanged otherwise.
    result.cellIndices = cellIdx;
  }
  return result;
};

// Trilinear value and gradient (gradient in cell-local [0,1]^3 coordinates)
// for the 8 corner scalars c0..c7, corner order matching the extraction loop:
// g index = i + 2*j + 4*k with i along x, j along y, k along z.
function trilinear(g, u) {
  var u0 = u[0], u1 = u[1], u2 = u[2]
    , v00 = g[0]*(1-u0) + g[1]*u0
    , v10 = g[2]*(1-u0) + g[3]*u0
    , v01 = g[4]*(1-u0) + g[5]*u0
    , v11 = g[6]*(1-u0) + g[7]*u0
    , v0  = v00*(1-u1) + v10*u1
    , v1  = v01*(1-u1) + v11*u1
    , dv0 = g[1]-g[0], dv1 = g[3]-g[2], dv2 = g[5]-g[4], dv3 = g[7]-g[6];
  return {
    value: v0*(1-u2) + v1*u2,
    grad: [
      (dv0*(1-u1) + dv1*u1)*(1-u2) + (dv2*(1-u1) + dv3*u1)*u2,
      ((v10-v00)*(1-u2) + (v11-v01)*u2),
      v1-v0
    ]
  };
}

// Squared twice-triangle-area (squared length of (b-a)x(c-a)): zero means a
// degenerate face; sign flips of the corresponding normal mean an inversion.
function faceNormal2(p, a, b, c) {
  var abx = p[b][0]-p[a][0], aby = p[b][1]-p[a][1], abz = p[b][2]-p[a][2]
    , acx = p[c][0]-p[a][0], acy = p[c][1]-p[a][1], acz = p[c][2]-p[a][2]
    , nx  = aby*acz - abz*acy
    , ny  = abz*acx - abx*acz
    , nz  = abx*acy - aby*acx;
  return [nx, ny, nz, nx*nx + ny*ny + nz*nz];
}

// Project a cell-local point onto the trilinear zero level set by damped
// Newton iteration, always staying inside (eps, 1-eps)^3. Returns null when
// the field gradient is effectively zero everywhere tried, in which case no
// reliable projection exists and the caller must keep the old coordinate.
function projectLevelSet(g, p, eps) {
  var q = [p[0], p[1], p[2]];
  for(var it=0; it<8; ++it) {
    var tri = trilinear(g, q);
    var g2  = tri.grad[0]*tri.grad[0]
            + tri.grad[1]*tri.grad[1]
            + tri.grad[2]*tri.grad[2];
    if(g2 <= RELAX_GRAD_EPS2) {
      return null;
    }
    if(Math.abs(tri.value) <= RELAX_RESID_TOL) {
      return q;
    }
    // Newton direction with a simple line search so each step actually
    // reduces |w| (trilinear fields are not globally convex).
    var a = tri.value / g2
      , dir = [-a*tri.grad[0], -a*tri.grad[1], -a*tri.grad[2]]
      , base = Math.abs(tri.value)
      , nq = null
      , t  = 1;
    for(var ls=0; ls<6; ++ls, t *= 0.5) {
      var cand = [q[0] + t*dir[0], q[1] + t*dir[1], q[2] + t*dir[2]];
      var clamped = false;
      for(var k=0; k<3; ++k) {
        if(cand[k] < eps) { cand[k] = eps; clamped = true; }
        else if(cand[k] > 1-eps) { cand[k] = 1-eps; clamped = true; }
      }
      if(Math.abs(trilinear(g, cand).value) < base) {
        nq = cand;
        break;
      }
      if(clamped) {
        break;
      }
    }
    if(!nq) {
      return q; // cannot improve further: return best point reached
    }
    q = nq;
  }
  return q;
}

// Optional geometric relaxation, Gibson-style:
//  * smoothing target is the centroid of the current one-ring neighbourhood
//  * every vertex stays inside the cell that produced it (its trilinear patch)
//  * the target is projected back onto the zero isosurface by damped Newton
//    iteration in the cell-local trilinear field, and the vertex moves only a
//    fraction of the way, backtracking until its residual does not increase
//    relative to the current position
//  * rounds are Jacobi: all candidates derive from the same old coordinates
//  * a round is only committed if no previously non-degenerate face becomes
//    zero-area or flipped; the step is first shortened together, and below
//    the step floor the vertices on the still-offending faces are frozen for
//    the round (they keep their old coordinates). If nothing can be repaired
//    the whole round (and the pass) is abandoned
//  * boundary ("open edge") vertices never move; near-zero gradient or the
//    absence of any legal candidate keeps the vertex at its old coordinate.
function relaxVertices(dims, scale, shift, vertices, faces,
                       cellIdx, cellCorners, iterations, initialStep) {
  var N = vertices.length;
  if(N === 0 || iterations <= 0) {
    return;
  }

  // One-ring adjacency: vertex -> unique vertices sharing a face with it.
  // Neighbours live in different owning cells, so everything downstream is
  // done in a common grid frame (cell index + cell-local coordinate).
  var neighbors = new Array(N)
    , seen = new Int32Array(N);
  for(var i=0; i<N; ++i) {
    neighbors[i] = [];
  }
  for(var f=0; f<faces.length; ++f) {
    var face = faces[f];
    for(var a=0; a<3; ++a) {
      var va = face[a];
      for(var b=0; b<3; ++b) {
        if(a !== b) {
          neighbors[va].push(face[b]);
        }
      }
    }
  }
  // Deduplicate each adjacency list (a neighbour can be shared by 2+ faces).
  for(var v=0, stamp=0; v<N; ++v) {
    var raw = neighbors[v], unique = [];
    ++stamp;
    for(var q=0; q<raw.length; ++q) {
      var nb = raw[q];
      if(seen[nb] !== stamp) {
        seen[nb] = stamp;
        unique.push(nb);
      }
    }
    neighbors[v] = unique;
  }

  // Boundary vertices: a vertex lying on the open boundary of the sampled
  // volume belongs to a cell touching a low or high slice on any axis. Such
  // vertices are pinned and keep their original coordinates.
  var pinned = new Uint8Array(N);
  for(var v=0; v<N; ++v) {
    var cell = cellIdx[v];
    if(cell[0] === 0 || cell[1] === 0 || cell[2] === 0 ||
       cell[0] === dims[0]-2 || cell[1] === dims[1]-2 || cell[2] === dims[2]-2) {
      pinned[v] = 1;
    }
  }

  // Precompute cell-local coordinates of the initial vertex positions and
  // their residuals. Local coordinates are the only thing the Newton step
  // touches; world coordinates follow via scale/shift.
  var local = new Array(N), residual = new Float64Array(N);
  for(var v=0; v<N; ++v) {
    var cell = cellIdx[v]
      , pos = vertices[v]
      , u   = [0,0,0];
    for(var k=0; k<3; ++k) {
      u[k] = (pos[k] - shift[k]) / scale[k] - cell[k];
      if(u[k] < 0) u[k] = 0; else if(u[k] > 1) u[k] = 1;
    }
    local[v] = u;
    residual[v] = Math.abs(trilinear(cellCorners[v], u).value);
  }

  // Reference normals for the flip/zero-area audit. Every face that is
  // non-degenerate before the pass starts keeps this original orientation as
  // its permanent reference, so a face cannot collapse in one round and
  // re-appear inverted in a later one. Faces degenerate at the start have no
  // orientation to protect; the first time such a face becomes non-degenerate
  // its normal is locked in as the reference then.
  var faceRef = new Array(faces.length);
  for(var f=0; f<faces.length; ++f) {
    faceRef[f] = faceNormal2(vertices, faces[f][0], faces[f][1], faces[f][2]);
  }

  var oldLocal = new Array(N)
    , candidate = new Array(N)
    , moved     = new Uint8Array(N)
    , eps       = 1e-9; // cell-local clamp margin, keeps every vertex strictly inside

  for(var iter=0; iter<iterations; ++iter) {
    // Jacobi: every candidate in this round starts from the same old coords.
    for(var v=0; v<N; ++v) {
      oldLocal[v] = [local[v][0], local[v][1], local[v][2]];
      candidate[v] = [local[v][0], local[v][1], local[v][2]];
      moved[v] = 0;
    }
    // Vertices frozen for this round only (a face they belong to could not
    // be kept non-degenerate / unflipped); a frozen vertex keeps its old
    // coordinate, exactly like a vertex with no legal candidate.
    var frozen = new Uint8Array(N);

    function buildCandidates(currentStep) {
      for(var v=0; v<N; ++v) {
        candidate[v] = [oldLocal[v][0], oldLocal[v][1], oldLocal[v][2]];
        moved[v] = 0;
      }
      for(var v=0; v<N; ++v) {
        if(pinned[v] || frozen[v] || neighbors[v].length === 0) {
          continue;
        }
        var cell = cellIdx[v]
          , g    = cellCorners[v];

        // Smoothing target: centroid of the current one-ring neighbours,
        // computed in the common grid frame (owning-cell index + local coord),
        // then expressed in this vertex's own cell-local coordinates.
        var tx = 0, ty = 0, tz = 0;
        for(var q=0; q<neighbors[v].length; ++q) {
          var nid = neighbors[v][q]
            , ncell = cellIdx[nid]
            , nu   = oldLocal[nid];
          tx += ncell[0] + nu[0];
          ty += ncell[1] + nu[1];
          tz += ncell[2] + nu[2];
        }
        var inv = 1 / neighbors[v].length;
        tx = tx * inv - cell[0];
        ty = ty * inv - cell[1];
        tz = tz * inv - cell[2];

        var u = oldLocal[v];

        // Full one-ring centroid as the smoothing target, clamped to the
        // cell, then projected onto the zero level set. One global step then
        // scales the whole displacement (tangential smoothing and normal
        // projection together), so shortening a round reins in both.
        var target = [tx, ty, tz];
        for(var k=0; k<3; ++k) {
          if(target[k] < eps) target[k] = eps;
          else if(target[k] > 1-eps) target[k] = 1-eps;
        }
        var q = projectLevelSet(g, target, eps);
        if(!q) {
          continue; // gradient ~ 0: no reliable projection, keep old coordinate
        }
        // Keep the projected target inside the owning cell as well.
        for(var k=0; k<3; ++k) {
          if(q[k] < eps) q[k] = eps;
          else if(q[k] > 1-eps) q[k] = 1-eps;
        }
        var qdx = q[0]-u[0], qdy = q[1]-u[1], qdz = q[2]-u[2];
        if(qdx*qdx + qdy*qdy + qdz*qdz <= 1e-24) {
          continue;
        }
        // Backtrack along u -> q until the residual does not increase. At
        // lam = 0 the point is u itself, whose residual equals the current
        // one, so a legal lam always exists (down to the numerical floor).
        var pu = null;
        for(var lam = currentStep; lam >= 1e-12; lam *= 0.5) {
          var trial = [u[0] + lam*qdx, u[1] + lam*qdy, u[2] + lam*qdz];
          if(Math.abs(trilinear(g, trial).value) <= residual[v] + RELAX_RESID_TOL) {
            pu = trial;
            break;
          }
        }
        if(!pu) {
          continue; // no legal candidate on the segment: keep old coordinate
        }
        var moveLen2 = (pu[0]-u[0])*(pu[0]-u[0])
                     + (pu[1]-u[1])*(pu[1]-u[1])
                     + (pu[2]-u[2])*(pu[2]-u[2]);
        if(moveLen2 <= 1e-24) {
          continue;
        }
        candidate[v] = pu;
        moved[v] = 1;
      }
    }

    // Whole-round audit using tentative world positions: any face that was
    // non-degenerate before must neither collapse to zero area nor flip.
    // Returns the indices of every offending face (full scan, no shortcut).
    function auditRound() {
      var tentative = new Array(N);
      for(var v=0; v<N; ++v) {
        var cell = cellIdx[v]
          , cu  = candidate[v];
        tentative[v] = [
          scale[0]*(cell[0] + cu[0]) + shift[0],
          scale[1]*(cell[1] + cu[1]) + shift[1],
          scale[2]*(cell[2] + cu[2]) + shift[2]
        ];
      }
      var bad = [];
      for(var f=0; f<faces.length; ++f) {
        var ref = faceRef[f];
        if(ref[3] <= RELAX_AREA_EPS2) {
          // Degenerate when the pass began (and not yet re-locked): it has
          // no orientation to protect this round. A newly gained orientation
          // is locked in at commit time, once the round is known to be kept.
          continue;
        }
        // Originally non-degenerate faces must stay non-degenerate and keep
        // their original orientation in every round.
        var cur = faceNormal2(tentative, faces[f][0], faces[f][1], faces[f][2]);
        if(cur[3] <= RELAX_AREA_EPS2 ||
           cur[0]*ref[0] + cur[1]*ref[1] + cur[2]*ref[2] < 0) {
          bad.push(f);
        }
      }
      return bad;
    }

    // First try shortening the step together; below the floor, freeze the
    // vertices on the offending faces (they keep their old coordinates) and
    // re-audit, until the round is clean or nothing is left free to move.
    var step = initialStep
      , bad  = null
      , gaveUp = false
      , maxAttempts = 64 + N; // halvings plus at most one freeze round per vertex
    for(var attempt=0; attempt<maxAttempts; ++attempt) {
      buildCandidates(step);
      bad = auditRound();
      if(bad.length === 0) {
        break;
      }
      if(step*0.5 >= RELAX_MIN_STEP) {
        step *= 0.5; // shorten the step together, then retry the same round
        continue;
      }
      var frozeAny = false;
      for(var bi=0; bi<bad.length; ++bi) {
        var face = faces[bad[bi]];
        for(var ai=0; ai<3; ++ai) {
          var bv = face[ai];
          if(!pinned[bv] && !frozen[bv]) {
            frozen[bv] = 1;
            frozeAny = true;
          }
        }
      }
      if(!frozeAny) {
        gaveUp = true; // cannot repair this round: abandon it entirely
        break;
      }
    }
    if(bad && bad.length > 0) {
      gaveUp = true; // attempts exhausted with offending faces still present
    }
    if(gaveUp) {
      break; // leave every vertex at the coordinates it had before this round
    }

    // Commit: copy candidates back, refresh residuals.
    var movedCount = 0;
    for(var v=0; v<N; ++v) {
      if(moved[v]) {
        local[v] = candidate[v];
        ++movedCount;
      }
      residual[v] = Math.abs(trilinear(cellCorners[v], local[v]).value);
      var cell = cellIdx[v]
        , lu   = local[v];
      vertices[v][0] = scale[0]*(cell[0] + lu[0]) + shift[0];
      vertices[v][1] = scale[1]*(cell[1] + lu[1]) + shift[1];
      vertices[v][2] = scale[2]*(cell[2] + lu[2]) + shift[2];
    }
    if(movedCount === 0) {
      break; // nothing legal left to do
    }
    // Lock in the orientation of faces that were degenerate at the start
    // but have gained real area in an accepted round. Original references of
    // the other faces are intentionally left untouched so the audit always
    // compares against the pre-pass orientation.
    for(var f=0; f<faces.length; ++f) {
      if(faceRef[f][3] <= RELAX_AREA_EPS2) {
        var locked = faceNormal2(vertices, faces[f][0], faces[f][1], faces[f][2]);
        if(locked[3] > RELAX_AREA_EPS2) {
          faceRef[f] = locked;
        }
      }
    }
  }
}
