// examples/unswitch.cpp
//
// End-to-end demonstration of the optional uniform-loop unswitch feature.
//
//   unswitch <output-dir>
//
// Compiles one material-style loop shader three ways with the same in-repo
// front end and NIR pipeline:
//   ordinary.glsl      - option off (the original dynamic loop stays)
//   unswitched.glsl    - kGlslOptionUnswitchUniformLoops on (two loop versions)
//   unswitched.metal   - the same NIR transformation through the Metal printer
// and writes report.txt with the real pass statistics. The generated GLSL is
// executed by the small CPU bridge from tests/unswitch_cpu_bridge.h (the bridge
// parses and runs the emitted program, never the source expression) and the
// option-off / option-on results are compared exactly for integer and side
// effect sequences and within the required numeric tolerance for colors.
//
// Builds as part of the glsl_optimizer CMake target set (task_support builds
// task_example from this file); only C/C++17, the in-repo library and the
// system compiler are used.

#include "glsl_optimizer.h"
#include "../tests/unswitch_cpu_bridge.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

const char* kSample = R"GLSL(
#version 430 core
uniform bool useTex;
uniform int iters;
uniform int breakAt;
uniform int continueAt;
uniform vec2 texScale;
uniform sampler2D atlas;
in vec2 uv;
out vec4 color;
layout(std430) buffer SeqBuf { int seq[]; };
void main() {
  vec4 acc = vec4(0.0);
  int writes = 0;
  for (int i = 0; i < iters; ++i) {
    if (i == breakAt) break;
    if (i == continueAt) continue;
    if (useTex) {
      acc += texture(atlas, uv + vec2(float(i)) * texScale);
    } else {
      acc += vec4(float(i) * 0.5, 0.25, 0.75, 1.0);
    }
    seq[writes] = i;
    writes += 1;
  }
  color = acc;
  seq[writes] = 999;
}
)GLSL";

bool write_file(const std::string& path, const std::string& text) {
   std::ofstream f(path, std::ios::binary | std::ios::trunc);
   if (!f)
      return false;
   f.write(text.data(), (std::streamsize)text.size());
   return (bool)f;
}

struct Row {
   unswitch_bridge::BridgeData data;
   const char* label;
};

int compare_runs(const std::string& ordinaryGL, const std::string& unswitchedGL,
                 const std::vector<Row>& rows, std::string& report) {
   int matched = 0;
   for (const Row& row : rows) {
      auto a = unswitch_bridge::execute_glsl(ordinaryGL, row.data);
      auto b = unswitch_bridge::execute_glsl(unswitchedGL, row.data);
      if (!a.ok || !b.ok) {
         std::fprintf(stderr, "bridge failed for row %s: %s / %s\n", row.label,
                      a.error.c_str(), b.error.c_str());
         return 1;
      }
      bool ok = unswitch_bridge::color_close(a.color, b.color) &&
                a.iterations == b.iterations && a.discarded == b.discarded &&
                a.writes.size() == b.writes.size() &&
                a.texCalls.size() == b.texCalls.size();
      for (size_t i = 0; ok && i < a.writes.size(); ++i) {
         if (a.writes[i].index != b.writes[i].index ||
             a.writes[i].value != b.writes[i].value)
            ok = false;
      }
      for (size_t i = 0; ok && i < a.texCalls.size(); ++i) {
         if (std::fabs(a.texCalls[i].x - b.texCalls[i].x) > 1e-9 ||
             std::fabs(a.texCalls[i].y - b.texCalls[i].y) > 1e-9)
            ok = false;
      }
      report += std::string("  row ") + row.label + ": " + (ok ? "MATCH" : "MISMATCH") +
                " iterations=" + std::to_string(a.iterations) +
                " ssbo_writes=" + std::to_string(a.writes.size()) +
                " texture_samples=" + std::to_string(a.texCalls.size()) + "\n";
      if (!ok) {
         std::fprintf(stderr, "execution mismatch for row %s\n", row.label);
         return 1;
      }
      ++matched;
   }
   report += "execution comparison: " + std::to_string(matched) + "/" +
             std::to_string(rows.size()) + " rows matched "
             "(color tolerance 1e-5 absolute + 1e-5 relative; "
             "integer/SSBO/discard sequences exact)\n";
   return 0;
}

} // namespace

int main(int argc, char** argv) {
   if (argc != 2) {
      std::fprintf(stderr, "usage: %s <output-dir>\n", argv[0]);
      return 2;
   }
   const std::string outDir = argv[1];
   std::error_code ec;
   std::filesystem::create_directories(outDir, ec);
   if (ec) {
      std::fprintf(stderr, "cannot create output directory %s: %s\n",
                   outDir.c_str(), ec.message().c_str());
      return 2;
   }

   std::string report;
   report += "glsl-optimizer uniform-loop unswitch example\n";
   report += "sample: embedded GLSL 430 core fragment shader with a uniform "
             "switch, uniform trip count, break/continue, a deterministic "
             "CPU texture callback and an SSBO write sequence\n";
   report += "context initial unswitch budget: 256 NIR instructions "
             "(glslopt_set_unswitch_budget may override; 0 disables)\n\n";

   glslopt_ctx* ctx = glslopt_initialize(kGlslTargetOpenGL);
   if (!ctx) {
      std::fprintf(stderr, "glslopt_initialize failed\n");
      return 2;
   }
   glslopt_set_max_unroll_iterations(ctx, 0);
   glslopt_set_unswitch_budget(ctx, 256);

   glslopt_shader* ordinary =
      glslopt_optimize(ctx, kGlslOptShaderFragment, kSample, 0);
   if (!ordinary || !glslopt_get_status(ordinary)) {
      std::fprintf(stderr, "ordinary compile failed: %s\n",
                   ordinary ? glslopt_get_log(ordinary) : "(null)");
      return 1;
   }
   const std::string ordinaryGL = glslopt_get_output(ordinary);

   glslopt_shader* unswitched = glslopt_optimize(
      ctx, kGlslOptShaderFragment, kSample, kGlslOptionUnswitchUniformLoops);
   if (!unswitched || !glslopt_get_status(unswitched)) {
      std::fprintf(stderr, "unswitched compile failed: %s\n",
                   unswitched ? glslopt_get_log(unswitched) : "(null)");
      return 1;
   }
   const std::string unswitchedGL = glslopt_get_output(unswitched);
   const glslopt_loop_unswitch_stats* st =
      glslopt_shader_get_unswitch_stats(unswitched);

   glslopt_ctx* metalCtx = glslopt_initialize(kGlslTargetMetal);
   if (!metalCtx) {
      std::fprintf(stderr, "metal context init failed\n");
      return 2;
   }
   glslopt_set_max_unroll_iterations(metalCtx, 0);
   glslopt_set_unswitch_budget(metalCtx, 256);
   glslopt_shader* metal = glslopt_optimize(
      metalCtx, kGlslOptShaderFragment, kSample, kGlslOptionUnswitchUniformLoops);
   if (!metal || !glslopt_get_status(metal)) {
      std::fprintf(stderr, "metal compile failed: %s\n",
                   metal ? glslopt_get_log(metal) : "(null)");
      return 1;
   }
   const std::string metalText = glslopt_get_output(metal);
   const glslopt_loop_unswitch_stats* mst =
      glslopt_shader_get_unswitch_stats(metal);

   report += "GLSL ordinary compile: OK\n";
   report += "GLSL unswitched compile: OK\n";
   report += std::string("  loops_versioned=") + std::to_string(st->loops_versioned) + "\n";
   report += "  instructions_charged=" + std::to_string(st->instructions_charged) + "\n";
   report += "  budget_rejections=" + std::to_string(st->budget_rejections) + "\n";
   report += "Metal unswitched compile: OK (same NIR production pass)\n";
   report += std::string("  metal loops_versioned=") + std::to_string(mst->loops_versioned) + "\n";
   report += "  metal instructions_charged=" + std::to_string(mst->instructions_charged) + "\n\n";

   std::vector<Row> rows = {
      {unswitch_bridge::BridgeData{}, "zero iterations"},
      [] {
         unswitch_bridge::BridgeData d;
         d.flag = false;
         d.iters = 5;
         d.breakAt = 2;
         return Row{d, "math with early break"};
      }(),
      [] {
         unswitch_bridge::BridgeData d;
         d.flag = true;
         d.iters = 4;
         d.continueAt = 1;
         return Row{d, "texture with continue"};
      }(),
   };
   if (compare_runs(ordinaryGL, unswitchedGL, rows, report) != 0)
      return 1;

   if (!write_file(outDir + "/ordinary.glsl", ordinaryGL) ||
       !write_file(outDir + "/unswitched.glsl", unswitchedGL) ||
       !write_file(outDir + "/unswitched.metal", metalText) ||
       !write_file(outDir + "/report.txt", report)) {
      std::fprintf(stderr, "failed to write output artifacts to %s\n", outDir.c_str());
      return 1;
   }

   // Capture the decisions before the result objects own the stats are freed.
   const unsigned glVersioned = st->loops_versioned;
   const unsigned glCharged = st->instructions_charged;
   const unsigned metalVersioned = mst->loops_versioned;

   glslopt_shader_delete(ordinary);
   glslopt_shader_delete(unswitched);
   glslopt_shader_delete(metal);
   glslopt_cleanup(ctx);
   glslopt_cleanup(metalCtx);

   std::printf("EXAMPLE_UNSWITCH_COMPLETE versioned=%u charged=%u metal_versioned=%u "
               "artifacts=%s/ordinary.glsl,%s/unswitched.glsl,%s/unswitched.metal,%s/report.txt\n",
               glVersioned, glCharged, metalVersioned,
               outDir.c_str(), outDir.c_str(), outDir.c_str(), outDir.c_str());
   return 0;
}
