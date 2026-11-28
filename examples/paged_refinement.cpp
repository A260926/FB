// -*- C++ -*-  Copyright (c) Microsoft Corporation; see LICENSE.

// Example: on-demand (paged) view-dependent refinement of a progressive mesh.
//
// Usage:
//   paged_refinement <input.srm> <output.m> [splits_per_page] [pages_per_batch]
//
// The input is a fully-coarsened ordinary SrMesh stream (*.srm, as produced by SrMesh::write_srm).  The program
// exports it into a directory plus fixed-size split pages, then drives a SrMeshPaged runtime entirely from those
// bytes: it starts with only the base mesh resident, repeatedly adapts toward a fixed viewpoint, fetches the
// requested pages in small batches, and finally writes the active triangle mesh as a GMesh .m file.  It prints the
// real request, residency, and active-face statistics at every batch.
//
// Only the C++ standard library and libHh are used; there is no networking, threading, GPU, or windowing.

#include <algorithm>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "libHh/GMesh.h"
#include "libHh/SrMesh.h"
#include "libHh/SrMeshPages.h"

using namespace hh;

namespace {

// Build an orthonormal camera frame looking from `eye` toward `target`, with world +z as the up hint.
Frame camera_frame(const Point& eye, const Point& target) {
  Vector view = target - eye;
  assertx(view.normalize());
  Vector up(0.f, 0.f, 1.f);
  if (abs(dot(view, up)) > 0.99f) up = Vector(0.f, 1.f, 0.f);
  Vector left = cross(up, view);
  assertx(left.normalize());
  Vector top = cross(view, left);
  return Frame(view, left, top, eye);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "Usage: " << (argc ? argv[0] : "paged_refinement")
              << " <input.srm> <output.m> [splits_per_page 1..64] [pages_per_batch]\n";
    return 2;
  }
  const char* input_path = argv[1];
  const char* output_path = argv[2];
  int splits_per_page = (argc > 3) ? std::stoi(argv[3]) : 4;
  int pages_per_batch = (argc > 4) ? std::stoi(argv[4]) : 2;
  if (splits_per_page < SrMeshPages::k_min_splits_per_page ||
      splits_per_page > SrMeshPages::k_max_splits_per_page) {
    std::cerr << "splits_per_page must be in [1, 64]\n";
    return 2;
  }
  if (pages_per_batch < 1) pages_per_batch = 1;

  // 1. Load the fully-coarsened source mesh through the unchanged resident entry point.
  SrMesh source;
  {
    std::ifstream ifs(input_path, std::ios::binary);
    if (!ifs) throw std::runtime_error(std::string("cannot open input ") + input_path);
    source.read_srm(ifs);
  }
  source.ok();

  // 2. Export the directory and the page byte streams.
  std::vector<uint8_t> directory_bytes;
  std::vector<std::vector<uint8_t>> page_bytes;
  SrMeshPages::export_pages(source, splits_per_page, directory_bytes, page_bytes);
  const int npages = int(page_bytes.size());

  // 3. Construct the paged runtime.  The budget holds every page so the viewpoint can fully converge; pages still
  //    arrive lazily in batches, and the cache starts empty (only the base mesh is active).
  SrMeshPaged paged(directory_bytes, npages);
  std::cout << "EXPORT nvsplits=" << paged.num_vsplits() << " pages=" << npages
            << " splits_per_page=" << splits_per_page << " directory_bytes=" << directory_bytes.size() << '\n';

  // A camera looking at the model center from a comfortable distance.
  const Bbox<float, 3>& bbox = source.get_bbox();
  const Point center = interp(bbox[0], bbox[1]);
  const float span = bbox.max_side();
  const Point eye = center + Vector(span * 2.5f, span * 2.5f, span * 1.5f);
  SrViewParams vp;
  vp.set_frame(camera_frame(eye, center));
  vp.set_zooms(V(1.f, 1.f));       // 45-degree half-angle viewport.
  vp.set_screen_thresh(0.f);       // Zero tolerance: drive every visible split to its most detailed state.
  paged.set_view_params(vp);

  // 4. Adapt, fetch requested pages in batches, and repeat until the front stops changing.
  int round = 0;
  int total_requests_seen = 0;
  for (;;) {
    ++round;
    paged.adapt_refinement();
    std::vector<int> pending = paged.pending_pages();
    total_requests_seen += int(pending.size());
    std::cout << "ROUND " << round << " pending=" << pending.size() << " resident="
              << paged.num_resident_pages() << "/" << paged.page_budget() << " pinned="
              << paged.num_pinned_pages() << " active_faces=" << paged.mesh().num_active_faces()
              << (paged.blocked_by_budget() ? " BLOCKED_BY_BUDGET" : "") << '\n';
    if (pending.empty()) {
      if (!paged.mesh().is_still_adapting() && !paged.mesh().is_still_morphing()) break;
      // No missing data but the front kept changing (e.g. a coarsening pass); run one more adaptation to settle.
      if (!paged.mesh().is_still_adapting()) break;
      continue;
    }
    const int deliver = std::min(pages_per_batch, int(pending.size()));
    for (int k = 0; k < deliver; ++k) {
      const int pid = pending[k];
      if (!paged.supply_page(pid, page_bytes[pid]))
        throw std::runtime_error("supply_page rejected a page produced by export_pages");
    }
    if (round > 100000) throw std::runtime_error("paged refinement did not converge");
  }
  paged.mesh().ok();

  // 5. Write the active mesh and summarize the real residency counts.
  GMesh active = paged.mesh().extract_gmesh();
  active.ok();
  {
    std::ofstream ofs(output_path, std::ios::binary);
    if (!ofs) throw std::runtime_error(std::string("cannot open output ") + output_path);
    active.write(ofs);
  }
  std::cout << "DONE rounds=" << round << " cumulative_requests=" << total_requests_seen
            << " resident_pages=" << paged.num_resident_pages() << " pinned_pages=" << paged.num_pinned_pages()
            << " active_vertices=" << paged.mesh().num_active_vertices()
            << " active_faces=" << paged.mesh().num_active_faces() << " output=" << output_path << '\n';
  return 0;
}
