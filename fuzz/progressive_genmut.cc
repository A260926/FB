/*
 * progressive_genmut.cc - Deterministic description generation and structured
 * mutation.
 *
 * Mutation always edits an existing description: the image identity
 * (dimensions, image seed, sampling) and every scan not involved in the
 * chosen edit are preserved byte-for-byte in the model.  A fresh description
 * is never regenerated to replace a mutated one.  Every candidate is re-run
 * through the structural validator, and only legal edits are returned.
 */

#include "progressive.h"

#include <algorithm>

namespace progressive {

std::vector<uint8_t> make_image(const CaseDescription &desc)
{
  std::vector<uint8_t> rgb((size_t)desc.width * desc.height * 3);
  Rng rng(desc.image_seed * 0x9e3779b97f4a7c15ULL + 0xabcdefULL);
  for (int y = 0; y < desc.height; y++) {
    for (int x = 0; x < desc.width; x++) {
      size_t p = ((size_t)y * desc.width + x) * 3;
      int base_r = desc.width > 1 ? x * 255 / (desc.width - 1) : 128;
      int base_g = desc.height > 1 ? y * 255 / (desc.height - 1) : 128;
      int base_b = (x + y) * 255 / (desc.width + desc.height);
      int nr = (int)rng.bounded(11) - 5;
      int ng = (int)rng.bounded(11) - 5;
      int nb = (int)rng.bounded(11) - 5;
      auto clamp8 = [](int v) {
        return v < 0 ? 0 : v > 255 ? 255 : v;
      };
      rgb[p] = (uint8_t)clamp8(base_r + nr);
      rgb[p + 1] = (uint8_t)clamp8(base_g + ng);
      rgb[p + 2] = (uint8_t)clamp8(base_b + nb);
    }
  }
  return rgb;
}

/* Locate JPEG marker offsets (the 0xFF prefix byte).  Stuffed FF/00 pairs in
 * entropy data are ignored, as are runs of padding FFs. */
static std::vector<size_t> find_markers(const std::vector<uint8_t> &jpeg)
{
  std::vector<size_t> markers;
  size_t i = 0;
  while (i + 1 < jpeg.size()) {
    if (jpeg[i] != 0xFF) {
      i++;
      continue;
    }
    size_t j = i;
    while (j < jpeg.size() && jpeg[j] == 0xFF)
      j++;
    if (j >= jpeg.size())
      break;
    uint8_t code = jpeg[j];
    if (code != 0) {
      markers.push_back(i);
      i = j + 1;
    } else {
      i = j + 1;              /* FF/00 stuffed entropy byte */
    }
  }
  return markers;
}

std::vector<SupplyPhase>
build_supply_plan(const std::vector<uint8_t> &jpeg, uint64_t seed)
{
  Rng rng(seed ^ 0x5177b1aULL);
  std::vector<size_t> markers = find_markers(jpeg);

  /* Candidate cut positions: byte offsets at which the stream is paused.
   * Each gets a suspension cycle count of 1..3. */
  struct Cut {
    size_t offset;
    int cycles;
  };
  std::vector<Cut> cuts;
  auto add_cut = [&](size_t off, int cycles) {
    if (off == 0 || off >= jpeg.size())
      return;
    for (const Cut &c: cuts)
      if (c.offset == off)
        return;
    cuts.push_back({ off, cycles });
  };

  /* Zero-byte suspension before the first byte is delivered. */
  cuts.push_back({ 0, 2 + rng.bounded(2) });
  /* Pause after a single byte. */
  add_cut(1, 1 + rng.bounded(2));

  /* Pauses inside marker length fields / marker payloads and at entropy
   * positions, including right before a restart marker. */
  for (size_t mi = 0; mi < markers.size(); mi++) {
    size_t m = markers[mi];
    if (m + 3 >= jpeg.size())
      continue;
    uint8_t code = jpeg[m + 1];
    if (code == 0xD8 || (code >= 0xD0 && code <= 0xD7) || code == 0xD9) {
      /* SOI, RSTn, EOI: a zero-length marker; pause just before it so the
       * entropy/backtrack machinery handles the boundary. */
      add_cut(m, 1 + rng.bounded(3));
      continue;
    }
    if (code == 0xDA) {
      /* SOS: pause inside the marker length (2 bytes past the prefix), then
       * again a few bytes into the entropy segment. */
      add_cut(m + 2, 1 + rng.bounded(2));
      add_cut(std::min(jpeg.size() - 1, m + 8 + rng.bounded(8)),
              2 + rng.bounded(2));
    } else {
      /* DQT/DHT/DRI/APPn: pause within the marker segment. */
      add_cut(m + 2 + rng.bounded(3), 1 + rng.bounded(2));
    }
  }

  /* A handful of purely entropy-segment pauses. */
  for (int k = 0; k < 6; k++) {
    size_t off = 1 + rng.bounded((int)jpeg.size() - 1);
    add_cut(off, 1 + rng.bounded(3));
  }

  std::sort(cuts.begin(), cuts.end(),
            [](const Cut &a, const Cut &b) { return a.offset < b.offset; });
  if (cuts.size() > 24)
    cuts.resize(24);

  std::vector<SupplyPhase> plan;
  size_t prev = 0;
  for (const Cut &c: cuts) {
    if (c.offset < prev)
      continue;
    SupplyPhase feed;
    feed.feed_bytes = c.offset - prev;
    feed.suspend_cycles = 0;
    plan.push_back(feed);
    SupplyPhase pause;
    pause.feed_bytes = 0;
    pause.suspend_cycles = c.cycles;   /* repeated no-data resumes */
    plan.push_back(pause);
    prev = c.offset;
  }
  /* Deliver everything remaining (clamped by the source manager). */
  SupplyPhase tail;
  tail.feed_bytes = jpeg.size() - prev;
  tail.suspend_cycles = 0;
  plan.push_back(tail);
  return plan;
}

CaseDescription generate_description(uint64_t master_seed, int index)
{
  Rng rng(master_seed ^ (0x100000001b3ULL * (uint64_t)(index + 1)));

  static const int dim_choices[] = { 8, 9, 16, 17, 24, 31, 32, 33, 48, 64 };
  CaseDescription d;
  for (int attempt = 0; attempt < 64; attempt++) {
    d = CaseDescription();
    d.width = dim_choices[rng.bounded(10)];
    d.height = dim_choices[rng.bounded(10)];
    d.image_seed = master_seed * 1000003ULL + (uint64_t)index * 97ULL +
                   rng.next_u64() % 100000ULL;

    static const int samp[][6] = {
      { 1, 1, 1, 1, 1, 1 },     /* 4:4:4 */
      { 2, 2, 1, 1, 1, 1 },     /* 4:2:0 */
      { 2, 1, 1, 1, 1, 1 },     /* 4:2:2 */
      { 4, 1, 1, 1, 1, 1 }
    };
    const int *s = samp[rng.bounded(4)];
    for (int i = 0; i < 6; i++)
      d.sampling[i] = s[i];

    d.restart_interval = rng.bounded(4) == 0 ?
                         (unsigned int)(1 + rng.bounded(8)) : 0;
    d.quality = 60 + rng.bounded(40);

    /* DC scans: one first scan plus dcAl refinement layers. */
    int dc_al = rng.bounded(3);            /* 0..2 */
    {
      ScanSpec first;
      first.components = { 0, 1, 2 };
      first.ss = 0;
      first.se = 0;
      first.ah = 0;
      first.al = dc_al;
      d.scans.push_back(first);
      for (int al = dc_al; al > 0; al--) {
        ScanSpec ref;
        ref.components = { 0, 1, 2 };
        ref.ss = 0;
        ref.se = 0;
        ref.ah = al;
        ref.al = al - 1;
        d.scans.push_back(ref);
      }
    }

    /* Two AC spectral bands; the first band of component 0 always gets at
     * least two refinement layers. */
    static const int splits[] = { 5, 8, 15, 31 };
    int split = splits[rng.bounded(4)];
    struct Band {
      int ss, se, start_al;
    };
    std::vector<Band> bands;
    bands.push_back({ 1, split, 1 + rng.bounded(2) });  /* 1..2 -> >=2 layers */
    bands.push_back({ split + 1, 63, rng.bounded(2) }); /* 0..1 */

    for (int comp = 0; comp < 3; comp++) {
      for (const Band &b: bands) {
        int start_al = b.start_al;
        if (comp != 0 && start_al == 2)
          start_al = 1;
        ScanSpec first;
        first.components = { comp };
        first.ss = b.ss;
        first.se = b.se;
        first.ah = 0;
        first.al = start_al;
        d.scans.push_back(first);
        for (int al = start_al; al > 0; al--) {
          ScanSpec ref;
          ref.components = { comp };
          ref.ss = b.ss;
          ref.se = b.se;
          ref.ah = al;
          ref.al = al - 1;
          d.scans.push_back(ref);
        }
      }
    }

    std::string reason;
    if (validate_description(d, reason) && (int)d.scans.size() <= kMaxScans)
      break;
  }

  /* The supply plan is filled in by the replay driver after encoding, but a
   * placeholder keeps the text format self-consistent if serialized early. */
  d.supply.push_back({ 1, 0 });
  d.supply.push_back((SupplyPhase){ (size_t)kMaxJpegBytes, 0 });
  return d;
}

/* Find the next AC scan of "comp" whose spectral start is "ss". */
static int find_scan(const CaseDescription &d, int comp, int ss, int ah)
{
  for (int i = 0; i < (int)d.scans.size(); i++) {
    const ScanSpec &s = d.scans[i];
    if ((int)s.components.size() == 1 && s.components[0] == comp &&
        s.ss == ss && s.ah == ah)
      return i;
    if (s.components.size() == 1 && s.components[0] == comp && s.ss == ss)
      return i;
  }
  return -1;
}

bool mutate_description(CaseDescription &desc, uint64_t seed,
                        std::string &reason)
{
  Rng rng(seed);
  CaseDescription original = desc;

  for (int attempt = 0; attempt < 128; attempt++) {
    CaseDescription cand = original;
    int op = rng.bounded(5);

    if (op == 0) {
      /* Move an AC band boundary within one component. */
      int comp = rng.bounded(3);
      std::vector<int> first_scans;
      for (int i = 0; i < (int)cand.scans.size(); i++) {
        const ScanSpec &s = cand.scans[i];
        if (s.components.size() == 1 && s.components[0] == comp &&
            s.ah == 0 && s.ss > 0 && s.se < 63)
          first_scans.push_back(i);
      }
      if (first_scans.empty())
        continue;
      int i = first_scans[rng.bounded((int)first_scans.size())];
      int next = find_scan(cand, comp, cand.scans[i].se + 1, 0);
      if (next < 0)
        continue;
      int span = cand.scans[next].se - cand.scans[i].ss + 1;
      int delta = 1 + rng.bounded(span - 1);
      if (rng.bounded(2))
        delta = -std::min(delta, cand.scans[i].se - cand.scans[i].ss);
      int new_se = cand.scans[i].se + delta;
      if (new_se < cand.scans[i].ss || new_se >= cand.scans[next].se)
        continue;
      cand.scans[i].se = new_se;
      cand.scans[next].ss = new_se + 1;
    } else if (op == 1) {
      /* Reorder two scans with disjoint component sets (per-component scan
       * order is preserved). */
      int a = rng.bounded((int)cand.scans.size());
      int b = rng.bounded((int)cand.scans.size());
      if (a == b)
        continue;
      const ScanSpec &sa = cand.scans[a];
      const ScanSpec &sb = cand.scans[b];
      bool overlap = false;
      for (int ca: sa.components)
        for (int cb: sb.components)
          if (ca == cb)
            overlap = true;
      if (overlap)
        continue;
      std::swap(cand.scans[a], cand.scans[b]);
    } else if (op == 2) {
      /* Add an AC refinement layer: split an Al=0 first AC scan into
       * Al=1 + Al=0.  Unselected scans are untouched. */
      std::vector<int> targets;
      for (int i = 0; i < (int)cand.scans.size(); i++) {
        const ScanSpec &s = cand.scans[i];
        if (s.components.size() == 1 && s.ss > 0 && s.ah == 0 && s.al == 0)
          targets.push_back(i);
      }
      if (targets.empty() || (int)cand.scans.size() >= kMaxScans)
        continue;
      int i = targets[rng.bounded((int)targets.size())];
      ScanSpec refinement = cand.scans[i];
      cand.scans[i].al = 1;
      refinement.ah = 1;
      refinement.al = 0;
      cand.scans.insert(cand.scans.begin() + i + 1, refinement);
    } else if (op == 3) {
      /* Remove one refinement layer by merging a two-layer chain. */
      bool changed = false;
      for (int i = 0; i + 1 < (int)cand.scans.size(); i++) {
        const ScanSpec &a = cand.scans[i];
        const ScanSpec &b = cand.scans[i + 1];
        if (a.components == b.components && a.ss == b.ss && a.se == b.se &&
            a.ah == 0 && a.al == 1 && b.ah == 1 && b.al == 0 &&
            rng.bounded(2)) {
          cand.scans[i].al = 0;
          cand.scans.erase(cand.scans.begin() + i + 1);
          changed = true;
          break;
        }
      }
      if (!changed)
        continue;
    } else {
      /* Restart interval edit (image identity and scans untouched). */
      cand.restart_interval = rng.bounded(2) ?
                              (unsigned int)(1 + rng.bounded(16)) : 0;
    }

    std::string why;
    if (validate_description(cand, why)) {
      cand.mutation_seed = seed;
      desc = cand;
      return true;
    }
  }

  reason = "no legal structured mutation found for this seed";
  return false;
}

}  /* namespace progressive */
