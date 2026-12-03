// tests/unswitch_target.cpp
//
// Registration-based task cases for the uniform-loop unswitch pass:
//   eligibility - real NIR cost accounting and acceptance/rejection rules
//   ssa         - hand-built real NIR programs with exits/continue/live-out,
//                 checked structurally after the transform
//   execution   - a small CPU bridge executes the GLSL actually emitted by
//                 the library, comparing option-off vs option-on results,
//                 SSBO order, texture callbacks and discard; plus the Metal
//                 output and a recompile of the optimized GLSL.
//
// This file defines the task_cases table consumed by task_support/driver.c.
// It has no main().

#include "task_support/check.h"

#include "glsl_optimizer.h"
#include "nir_unswitch.h"

#include "compiler/nir/nir.h"
#include "compiler/nir/nir_builder.h"
#include "compiler/nir/nir_control_flow.h"
#include "compiler/glsl_types.h"

#include "unswitch_cpu_bridge.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <set>
#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// NIR test fixtures
// ---------------------------------------------------------------------------

static nir_shader*
test_nir_shader(mesa_shader_stage stage = MESA_SHADER_FRAGMENT)
{
   void* mem = ralloc_context(nullptr);
   nir_shader* nir = nir_shader_create(mem, stage, nullptr);
   nir_function* fn = nir_function_create(nir, "main");
   fn->is_entrypoint = true;
   nir_function_impl_create(fn);
   return nir;
}

static nir_variable*
add_uniform(nir_shader* nir, const glsl_type* type, const char* name)
{
   return nir_variable_create(nir, nir_var_uniform, type, name);
}

// nir_phi_instr_add_src does not link the use list for a phi that is already
// inserted; test fixtures add late sources through this helper.
static void
add_phi_src_linked(nir_phi_instr* phi, nir_block* pred, nir_def* def)
{
   nir_phi_src* ps = nir_phi_instr_add_src(phi, pred, def);
   list_addtail(&ps->src.use_link, &def->uses);
}

// Independent instruction count over a loop subtree (the test's own tally).
static unsigned
test_count_loop_instrs(nir_loop* loop)
{
   unsigned n = 0;
   nir_foreach_block_in_cf_node(block, &loop->cf_node) {
      nir_foreach_instr(instr, block)
         ++n;
   }
   return n;
}

static int
test_count_loops(nir_function_impl* impl)
{
   int n = 0;
   std::function<void(struct exec_list*)> walk = [&](struct exec_list* list) {
      foreach_list_typed(nir_cf_node, cf, node, list) {
         if (cf->type == nir_cf_node_loop) {
            ++n;
            auto* lp = nir_cf_node_as_loop(cf);
            walk(&lp->body);
            walk(&lp->continue_list);
         } else if (cf->type == nir_cf_node_if) {
            auto* nif = nir_cf_node_as_if(cf);
            walk(&nif->then_list);
            walk(&nif->else_list);
         }
      }
   };
   walk(&impl->body);
   return n;
}

static int
test_count_loops_in_list(struct exec_list* list)
{
   int n = 0;
   std::function<void(struct exec_list*)> walk = [&](struct exec_list* l) {
      foreach_list_typed(nir_cf_node, cf, node, l) {
         if (cf->type == nir_cf_node_loop) {
            ++n;
            auto* lp = nir_cf_node_as_loop(cf);
            walk(&lp->body);
            walk(&lp->continue_list);
         } else if (cf->type == nir_cf_node_if) {
            auto* nif = nir_cf_node_as_if(cf);
            walk(&nif->then_list);
            walk(&nif->else_list);
         }
      }
   };
   walk(list);
   return n;
}

static int
test_count_ifs(nir_cf_node* node)
{
   int n = 0;
   std::function<void(struct exec_list*)> walk = [&](struct exec_list* list) {
      foreach_list_typed(nir_cf_node, cf, node, list) {
         if (cf->type == nir_cf_node_if) {
            ++n;
            auto* nif = nir_cf_node_as_if(cf);
            walk(&nif->then_list);
            walk(&nif->else_list);
         } else if (cf->type == nir_cf_node_loop) {
            auto* lp = nir_cf_node_as_loop(cf);
            walk(&lp->body);
            walk(&lp->continue_list);
         }
      }
   };
   if (node->type == nir_cf_node_loop) {
      auto* lp = nir_cf_node_as_loop(node);
      walk(&lp->body);
      walk(&lp->continue_list);
   } else if (node->type == nir_cf_node_if) {
      auto* nif = nir_cf_node_as_if(node);
      walk(&nif->then_list);
      walk(&nif->else_list);
   }
   return n;
}

static void
index_and_validate(nir_shader* nir, const char* when)
{
   nir_function_impl* impl = nir_shader_get_entrypoint(nir);
   nir_index_blocks(impl);
   nir_index_ssa_defs(impl);
   nir_validate_shader(nir, when);
}

// Canonical counted loop with a uniform bool candidate if. The builder cursor
// is where the loop is inserted. variant=1 makes the candidate depend on the
// loop induction phi; input_cond/ssbo select forbidden condition sources.
static nir_loop*
build_counted_loop(nir_shader* nir, nir_function_impl* impl, nir_builder& b,
                   nir_variable* uSwitch, nir_variable* uCount,
                   unsigned* count_out, bool variant = false,
                   bool ssbo = false, bool input_cond = false,
                   bool vec_const_index = false, bool vec_dyn_index = false)
{
   nir_def* zero = nir_imm_int(&b, 0);
   nir_def* one = nir_imm_int(&b, 1);
   nir_loop* loop = nir_push_loop(&b);

   nir_phi_instr* cntPhi = nir_phi_instr_create(nir);
   nir_def_init(&cntPhi->instr, &cntPhi->def, 1, 32);
   nir_builder_instr_insert(&b, &cntPhi->instr);
   nir_def* cnt = &cntPhi->def;

   nir_def* bound = nir_load_deref(&b, nir_build_deref_var(&b, uCount));
   nir_break_if(&b, nir_ige(&b, cnt, bound));

   nir_def* cond = nullptr;
   if (variant) {
      cond = nir_ieq(&b, cnt, zero);
   } else if (input_cond) {
      nir_variable* vin = nir_variable_create(nir, nir_var_shader_in, glsl_float_type(), "vIn");
      nir_def* v = nir_load_deref(&b, nir_build_deref_var(&b, vin));
      cond = nir_flt(&b, v, nir_imm_float(&b, 0.5f));
   } else if (ssbo) {
      nir_variable* buf = nir_variable_create(nir, nir_var_mem_ssbo, glsl_int_type(), "buf");
      nir_def* v = nir_load_deref(&b, nir_build_deref_var(&b, buf));
      cond = nir_ine(&b, v, zero);
   } else if (vec_const_index || vec_dyn_index) {
      // Constant/dynamic component indexing on a vector is only legal in NIR
      // for vec-indexable modes (UBO here); the pass accepts bounded UBO reads.
      nir_variable* uv4 = nir_variable_create(nir, nir_var_mem_ubo,
                                            glsl_vec4_type(), "uVec");
      nir_deref_instr* base = nir_build_deref_var(&b, uv4);
      nir_deref_instr* idx = vec_dyn_index
                                 ? nir_build_deref_array(&b, base, cnt)
                                 : nir_build_deref_array_imm(&b, base, 2);
      nir_def* v = nir_load_deref(&b, idx);
      cond = nir_flt(&b, v, nir_imm_float(&b, 0.5f));
   } else {
      cond = nir_load_deref(&b, nir_build_deref_var(&b, uSwitch));
   }

   nir_if* cand = nir_push_if(&b, cond);
   nir_def* tadd = nir_iadd(&b, cnt, nir_imm_int(&b, 7));
   (void)tadd;
   nir_push_else(&b, cand);
   nir_def* fsub = nir_isub(&b, cnt, nir_imm_int(&b, 3));
   (void)fsub;
   nir_pop_if(&b, cand);

   nir_def* next = nir_iadd(&b, cnt, one);
   nir_block* back = nir_cursor_current_block(b.cursor);
   nir_block* entry_pred = nir_cf_node_as_block(nir_cf_node_prev(&loop->cf_node));
   add_phi_src_linked(cntPhi, entry_pred, zero);
   add_phi_src_linked(cntPhi, back, next);

   nir_pop_loop(&b, loop);

   if (count_out)
      *count_out = test_count_loop_instrs(loop);
   return loop;
}

// Loop with two break exits, a uniform candidate if and a counter live-out
// stored to the shader output after the loop.
static nir_loop*
build_multi_exit_loop(nir_shader* nir, nir_function_impl* impl, nir_builder& b,
                      nir_variable* uSwitch, nir_variable* uCount,
                      nir_variable* outColor)
{
   nir_def* zero = nir_imm_int(&b, 0);
   nir_def* one = nir_imm_int(&b, 1);
   nir_loop* loop = nir_push_loop(&b);

   nir_phi_instr* cntPhi = nir_phi_instr_create(nir);
   nir_def_init(&cntPhi->instr, &cntPhi->def, 1, 32);
   nir_builder_instr_insert(&b, &cntPhi->instr);
   nir_def* cnt = &cntPhi->def;

   nir_def* bound = nir_load_deref(&b, nir_build_deref_var(&b, uCount));
   nir_break_if(&b, nir_ige(&b, cnt, bound));

   nir_def* sw = nir_load_deref(&b, nir_build_deref_var(&b, uSwitch));
   nir_if* cand = nir_push_if(&b, sw);
   nir_def* tadd = nir_iadd(&b, cnt, nir_imm_int(&b, 7));
   (void)tadd;
   nir_push_else(&b, cand);
   nir_def* fsub = nir_isub(&b, cnt, nir_imm_int(&b, 3));
   (void)fsub;
   nir_pop_if(&b, cand);

   nir_break_if(&b, nir_ieq(&b, cnt, nir_imm_int(&b, 3)));

   nir_def* next = nir_iadd(&b, cnt, one);
   nir_block* back = nir_cursor_current_block(b.cursor);
   nir_block* entry_pred = nir_cf_node_as_block(nir_cf_node_prev(&loop->cf_node));
   add_phi_src_linked(cntPhi, entry_pred, zero);
   add_phi_src_linked(cntPhi, back, next);
   nir_pop_loop(&b, loop);

   nir_deref_instr* outD = nir_build_deref_var(&b, outColor);
   nir_def* vec = nir_vec4(&b, nir_i2f32(&b, cnt), nir_imm_float(&b, 0.5f),
                            nir_imm_float(&b, 0.25f), nir_imm_float(&b, 1.0f));
   nir_store_deref(&b, outD, vec, 0xf);
   return loop;
}

// Loop with a real continue construct and a conditional continue. The test
// runs nir_lower_continue_constructs before the unswitch pass, matching the
// production staging point.
static nir_loop*
build_continue_loop(nir_shader* nir, nir_function_impl* impl, nir_builder& b,
                    nir_variable* uSwitch, nir_variable* uCount)
{
   nir_def* zero = nir_imm_int(&b, 0);
   nir_def* one = nir_imm_int(&b, 1);
   nir_loop* loop = nir_push_loop(&b);
   nir_loop_add_continue_construct(loop);

   nir_phi_instr* cntPhi = nir_phi_instr_create(nir);
   nir_def_init(&cntPhi->instr, &cntPhi->def, 1, 32);
   nir_builder_instr_insert(&b, &cntPhi->instr);
   nir_def* cnt = &cntPhi->def;

   nir_def* bound = nir_load_deref(&b, nir_build_deref_var(&b, uCount));
   nir_break_if(&b, nir_ige(&b, cnt, bound));

   nir_if* ci = nir_push_if(&b, nir_ieq(&b, cnt, nir_imm_int(&b, 1)));
   nir_jump(&b, nir_jump_continue);
   nir_pop_if(&b, ci);

   nir_def* sw = nir_load_deref(&b, nir_build_deref_var(&b, uSwitch));
   nir_if* cand = nir_push_if(&b, sw);
   nir_def* tadd = nir_iadd(&b, cnt, nir_imm_int(&b, 7));
   (void)tadd;
   nir_push_else(&b, cand);
   nir_def* fsub = nir_isub(&b, cnt, nir_imm_int(&b, 3));
   (void)fsub;
   nir_pop_if(&b, cand);

   nir_def* next = nir_iadd(&b, cnt, one);
   nir_block* back = nir_cursor_current_block(b.cursor);
   nir_block* entry_pred = nir_cf_node_as_block(nir_cf_node_prev(&loop->cf_node));
   add_phi_src_linked(cntPhi, entry_pred, zero);
   add_phi_src_linked(cntPhi, back, next);
   nir_pop_loop(&b, loop);
   return loop;
}

// The single top-level wrapper if installed by the pass.
static nir_if*
find_top_wrapper(nir_function_impl* impl)
{
   nir_if* found = nullptr;
   foreach_list_typed(nir_cf_node, cf, node, &impl->body) {
      if (cf->type == nir_cf_node_if) {
         if (found)
            return nullptr;
         found = nir_cf_node_as_if(cf);
      }
   }
   return found;
}

static bool
cf_node_inside_loop(nir_cf_node* node)
{
   for (nir_cf_node* n = node->parent; n; n = n->parent) {
      if (n->type == nir_cf_node_loop)
         return true;
   }
   return false;
}

// Backward SSA cone: does the def `start` (e.g. a store value) ultimately
// depend on `wanted` (the merged phi)?
static bool
cone_contains_def(nir_def* start, nir_def* wanted)
{
   std::vector<nir_def*> stack{start};
   std::set<nir_def*> seen;
   while (!stack.empty()) {
      nir_def* d = stack.back();
      stack.pop_back();
      if (!d || !seen.insert(d).second)
         continue;
      if (d == wanted)
         return true;
      nir_instr* in = nir_def_instr(d);
      nir_foreach_src(in, [](nir_src* src, void* state) -> bool {
         auto* st = static_cast<std::vector<nir_def*>*>(state);
         if (src->ssa)
            st->push_back(src->ssa);
         return true;
      }, &stack);
   }
   return false;
}

// ---------------------------------------------------------------------------
// eligibility group
// ---------------------------------------------------------------------------

static int
case_elig_budget_exact_and_one_short(void)
{
   // Exact budget accepts.
   {
      nir_shader* nir = test_nir_shader();
      nir_function_impl* impl = nir_shader_get_entrypoint(nir);
      nir_variable* uSw = add_uniform(nir, glsl_bool_type(), "uSwitch");
      nir_variable* uCnt = add_uniform(nir, glsl_int_type(), "uCount");
      nir_builder b = nir_builder_create(impl);
      b.cursor = nir_before_impl(impl);
      unsigned loop_count = 0;
      build_counted_loop(nir, impl, b, uSw, uCnt, &loop_count);
      index_and_validate(nir, "elig exact fixture");
      const unsigned slice = 2; // deref_var + load_deref of the bool uniform
      const unsigned cost = loop_count + slice;

      glslopt_loop_unswitch_stats st{};
      bool changed = glslopt_unswitch_uniform_loops(nir, cost, &st);
      TASK_CHECK(changed);
      TASK_CHECK(st.loops_versioned == 1);
      TASK_CHECK(st.instructions_charged == cost);
      TASK_CHECK(st.budget_rejections == 0);
      TASK_CHECK(test_count_loops(impl) == 2);
      nir_validate_shader(nir, "elig exact result");
   }
   // One instruction short: whole candidate untouched, rejection counted.
   {
      nir_shader* nir = test_nir_shader();
      nir_function_impl* impl = nir_shader_get_entrypoint(nir);
      nir_variable* uSw = add_uniform(nir, glsl_bool_type(), "uSwitch");
      nir_variable* uCnt = add_uniform(nir, glsl_int_type(), "uCount");
      nir_builder b = nir_builder_create(impl);
      b.cursor = nir_before_impl(impl);
      unsigned loop_count = 0;
      nir_loop* loop = build_counted_loop(nir, impl, b, uSw, uCnt, &loop_count);
      index_and_validate(nir, "elig short fixture");
      const unsigned cost = loop_count + 2;
      const int ifs_before = test_count_ifs(&loop->cf_node);

      glslopt_loop_unswitch_stats st{};
      bool changed = glslopt_unswitch_uniform_loops(nir, cost - 1, &st);
      TASK_CHECK(!changed);
      TASK_CHECK(st.loops_versioned == 0);
      TASK_CHECK(st.instructions_charged == 0);
      TASK_CHECK(st.budget_rejections == 1);
      TASK_CHECK(test_count_loops(impl) == 1);
      TASK_CHECK(test_count_ifs(&loop->cf_node) == ifs_before);
      nir_validate_shader(nir, "elig short result");
   }
   return 0;
}

static int
case_elig_two_sibling_loops_full(void)
{
   nir_shader* nir = test_nir_shader();
   nir_function_impl* impl = nir_shader_get_entrypoint(nir);
   nir_variable* uSw = add_uniform(nir, glsl_bool_type(), "uSwitch");
   nir_variable* uCnt = add_uniform(nir, glsl_int_type(), "uCount");
   nir_builder b = nir_builder_create(impl);
   b.cursor = nir_before_impl(impl);
   unsigned c1 = 0, c2 = 0;
   nir_loop* l1 = build_counted_loop(nir, impl, b, uSw, uCnt, &c1);
   nir_loop* l2 = build_counted_loop(nir, impl, b, uSw, uCnt, &c2);
   TASK_CHECK(c1 == c2);
   index_and_validate(nir, "elig siblings fixture");

   glslopt_loop_unswitch_stats st{};
   bool changed = glslopt_unswitch_uniform_loops(nir, 100000, &st);
   TASK_CHECK(changed);
   TASK_CHECK(st.loops_versioned == 2);
   TASK_CHECK(st.budget_rejections == 0);
   TASK_CHECK(st.instructions_charged == 2 * (c1 + 2));
   TASK_CHECK(test_count_loops(impl) == 4);
   nir_validate_shader(nir, "elig siblings result");
   (void)l1; (void)l2;
   return 0;
}

static int
case_elig_sibling_budget_short_second(void)
{
   nir_shader* nir = test_nir_shader();
   nir_function_impl* impl = nir_shader_get_entrypoint(nir);
   nir_variable* uSw = add_uniform(nir, glsl_bool_type(), "uSwitch");
   nir_variable* uCnt = add_uniform(nir, glsl_int_type(), "uCount");
   nir_builder b = nir_builder_create(impl);
   b.cursor = nir_before_impl(impl);
   unsigned c1 = 0, c2 = 0;
   build_counted_loop(nir, impl, b, uSw, uCnt, &c1);
   build_counted_loop(nir, impl, b, uSw, uCnt, &c2);
   index_and_validate(nir, "elig sibling budget fixture");

   const unsigned each = c1 + 2;
   glslopt_loop_unswitch_stats st{};
   // Enough for the first sibling, one short for the second.
   bool changed = glslopt_unswitch_uniform_loops(nir, each + each - 1, &st);
   TASK_CHECK(changed);
   TASK_CHECK(st.loops_versioned == 1);
   TASK_CHECK(st.budget_rejections == 1);
   TASK_CHECK(st.instructions_charged == each);
   TASK_CHECK(test_count_loops(impl) == 3); // one versioned loop -> 2 clones + 1 untouched
   nir_validate_shader(nir, "elig sibling budget result");
   return 0;
}

static int
case_elig_nested_loops_inner_first(void)
{
   nir_shader* nir = test_nir_shader();
   nir_function_impl* impl = nir_shader_get_entrypoint(nir);
   nir_variable* uSw = add_uniform(nir, glsl_bool_type(), "uSwitch");
   nir_variable* uCnt = add_uniform(nir, glsl_int_type(), "uCount");
   nir_builder b = nir_builder_create(impl);
   b.cursor = nir_before_impl(impl);

   nir_def* zero = nir_imm_int(&b, 0);
   nir_loop* outer = nir_push_loop(&b);
   nir_phi_instr* outerPhi = nir_phi_instr_create(nir);
   nir_def_init(&outerPhi->instr, &outerPhi->def, 1, 32);
   nir_builder_instr_insert(&b, &outerPhi->instr);
   nir_def* ocnt = &outerPhi->def;
   nir_def* obound = nir_load_deref(&b, nir_build_deref_var(&b, uCnt));
   nir_break_if(&b, nir_ige(&b, ocnt, obound));
   nir_def* osw = nir_load_deref(&b, nir_build_deref_var(&b, uSw));
   nir_if* ocand = nir_push_if(&b, osw);
   nir_iadd(&b, ocnt, nir_imm_int(&b, 11));
   nir_push_else(&b, ocand);
   nir_isub(&b, ocnt, nir_imm_int(&b, 5));
   nir_pop_if(&b, ocand);

   unsigned inner_count = 0;
   nir_loop* inner = build_counted_loop(nir, impl, b, uSw, uCnt, &inner_count);
   (void)inner;

   nir_def* one2 = nir_imm_int(&b, 1);
   nir_def* onext = nir_iadd(&b, ocnt, one2);
   nir_block* oback = nir_cursor_current_block(b.cursor);
   nir_block* oentry = nir_cf_node_as_block(nir_cf_node_prev(&outer->cf_node));
   add_phi_src_linked(outerPhi, oentry, zero);
   add_phi_src_linked(outerPhi, oback, onext);
   nir_pop_loop(&b, outer);

   unsigned outer_built = test_count_loop_instrs(outer);
   index_and_validate(nir, "elig nested fixture");

   glslopt_loop_unswitch_stats st{};
   bool changed = glslopt_unswitch_uniform_loops(nir, 1000000, &st);
   TASK_CHECK(changed);
   TASK_CHECK(st.loops_versioned == 2);
   TASK_CHECK(st.budget_rejections == 0);
   // Inner is processed first at its original cost; the outer charge is computed
   // against its current (already duplicated) instruction count, so the total
   // exceeds the sum of the two original conservative costs.
   TASK_CHECK(st.instructions_charged >= (outer_built + 2) + (inner_count + 2));
   // 2 outer clones, each containing the inner transform's 2 clones => 6 loops.
   TASK_CHECK(test_count_loops(impl) == 6);
   nir_validate_shader(nir, "elig nested result");
   return 0;
}

static int
case_elig_repeated_pass(void)
{
   nir_shader* nir = test_nir_shader();
   nir_function_impl* impl = nir_shader_get_entrypoint(nir);
   nir_variable* uSw = add_uniform(nir, glsl_bool_type(), "uSwitch");
   nir_variable* uCnt = add_uniform(nir, glsl_int_type(), "uCount");
   nir_builder b = nir_builder_create(impl);
   b.cursor = nir_before_impl(impl);
   build_counted_loop(nir, impl, b, uSw, uCnt, nullptr);
   index_and_validate(nir, "elig repeat fixture");

   glslopt_loop_unswitch_stats st1{};
   TASK_CHECK(glslopt_unswitch_uniform_loops(nir, 100000, &st1));
   TASK_CHECK(st1.loops_versioned == 1);
   nir_validate_shader(nir, "elig repeat first");

   glslopt_loop_unswitch_stats st2{};
   TASK_CHECK(!glslopt_unswitch_uniform_loops(nir, 100000, &st2));
   TASK_CHECK(st2.loops_versioned == 0);
   TASK_CHECK(st2.instructions_charged == 0);
   TASK_CHECK(st2.budget_rejections == 0);
   TASK_CHECK(test_count_loops(impl) == 2);
   nir_validate_shader(nir, "elig repeat second");
   return 0;
}

static int
case_elig_loop_variant_induction(void)
{
   nir_shader* nir = test_nir_shader();
   nir_function_impl* impl = nir_shader_get_entrypoint(nir);
   nir_variable* uSw = add_uniform(nir, glsl_bool_type(), "uSwitch");
   nir_variable* uCnt = add_uniform(nir, glsl_int_type(), "uCount");
   nir_builder b = nir_builder_create(impl);
   b.cursor = nir_before_impl(impl);
   nir_loop* loop = build_counted_loop(nir, impl, b, uSw, uCnt, nullptr, true);
   index_and_validate(nir, "elig variant fixture");
   const int ifs_before = test_count_ifs(&loop->cf_node);

   glslopt_loop_unswitch_stats st{};
   TASK_CHECK(!glslopt_unswitch_uniform_loops(nir, 100000, &st));
   TASK_CHECK(st.loops_versioned == 0);
   TASK_CHECK(st.budget_rejections == 0);
   TASK_CHECK(test_count_loops(impl) == 1);
   TASK_CHECK(test_count_ifs(&loop->cf_node) == ifs_before);
   nir_validate_shader(nir, "elig variant result");
   return 0;
}

static int
case_elig_fixed_varying_input(void)
{
   nir_shader* nir = test_nir_shader();
   nir_function_impl* impl = nir_shader_get_entrypoint(nir);
   nir_variable* uSw = add_uniform(nir, glsl_bool_type(), "uSwitch");
   nir_variable* uCnt = add_uniform(nir, glsl_int_type(), "uCount");
   nir_builder b = nir_builder_create(impl);
   b.cursor = nir_before_impl(impl);
   build_counted_loop(nir, impl, b, uSw, uCnt, nullptr, false, false, true);
   index_and_validate(nir, "elig input fixture");

   glslopt_loop_unswitch_stats st{};
   TASK_CHECK(!glslopt_unswitch_uniform_loops(nir, 100000, &st));
   TASK_CHECK(st.loops_versioned == 0);
   TASK_CHECK(test_count_loops(impl) == 1);
   nir_validate_shader(nir, "elig input result");
   return 0;
}

static int
case_elig_storage_read_rejected(void)
{
   nir_shader* nir = test_nir_shader();
   nir_function_impl* impl = nir_shader_get_entrypoint(nir);
   nir_variable* uSw = add_uniform(nir, glsl_bool_type(), "uSwitch");
   nir_variable* uCnt = add_uniform(nir, glsl_int_type(), "uCount");
   nir_builder b = nir_builder_create(impl);
   b.cursor = nir_before_impl(impl);
   build_counted_loop(nir, impl, b, uSw, uCnt, nullptr, false, true);
   index_and_validate(nir, "elig ssbo fixture");

   glslopt_loop_unswitch_stats st{};
   TASK_CHECK(!glslopt_unswitch_uniform_loops(nir, 100000, &st));
   TASK_CHECK(st.loops_versioned == 0);
   TASK_CHECK(st.budget_rejections == 0);
   TASK_CHECK(test_count_loops(impl) == 1);
   nir_validate_shader(nir, "elig ssbo result");
   return 0;
}

static int
case_elig_uniform_vector_index_rules(void)
{
   // Constant in-bounds vector index is supported and counted in the slice.
   {
      nir_shader* nir = test_nir_shader();
      nir_function_impl* impl = nir_shader_get_entrypoint(nir);
      nir_variable* uSw = add_uniform(nir, glsl_bool_type(), "uSwitch");
      nir_variable* uCnt = add_uniform(nir, glsl_int_type(), "uCount");
      nir_builder b = nir_builder_create(impl);
      b.cursor = nir_before_impl(impl);
      unsigned lc = 0;
      build_counted_loop(nir, impl, b, uSw, uCnt, &lc, false, false, false, true);
      index_and_validate(nir, "elig vec const fixture");
      // Slice: flt compare, load_deref, array deref, var deref, the constant
      // index (2) and the constant 0.5 operand => 6 copied instructions.
      glslopt_loop_unswitch_stats st{};
      TASK_CHECK(glslopt_unswitch_uniform_loops(nir, 100000, &st));
      TASK_CHECK(st.loops_versioned == 1);
      TASK_CHECK(st.instructions_charged == lc + 6);
      nir_validate_shader(nir, "elig vec const result");
   }
   // Dynamic (loop-variant) index is rejected.
   {
      nir_shader* nir = test_nir_shader();
      nir_function_impl* impl = nir_shader_get_entrypoint(nir);
      nir_variable* uSw = add_uniform(nir, glsl_bool_type(), "uSwitch");
      nir_variable* uCnt = add_uniform(nir, glsl_int_type(), "uCount");
      nir_builder b = nir_builder_create(impl);
      b.cursor = nir_before_impl(impl);
      build_counted_loop(nir, impl, b, uSw, uCnt, nullptr, false, false,
                         false, false, true);
      index_and_validate(nir, "elig vec dyn fixture");
      glslopt_loop_unswitch_stats st{};
      TASK_CHECK(!glslopt_unswitch_uniform_loops(nir, 100000, &st));
      TASK_CHECK(st.loops_versioned == 0);
      TASK_CHECK(test_count_loops(impl) == 1);
      nir_validate_shader(nir, "elig vec dyn result");
   }
   return 0;
}

static int
case_elig_option_scope_gate(void)
{
   auto expect_fail = [](glslopt_target tgt, glslopt_shader_type stage,
                         const char* src) -> bool {
      glslopt_ctx* ctx = glslopt_initialize(tgt);
      if (!ctx)
         return false;
      glslopt_set_unswitch_budget(ctx, 100000);
      glslopt_shader* s = glslopt_optimize(ctx, stage, src,
                                          kGlslOptionUnswitchUniformLoops);
      bool ok = s && !glslopt_get_status(s) && glslopt_get_log(s) &&
                std::strstr(glslopt_get_log(s), "UnswitchUniformLoops") != nullptr;
      if (s)
         glslopt_shader_delete(s);
      glslopt_cleanup(ctx);
      return ok;
   };

   const char* v420 =
      "#version 420 core\nuniform bool f;out vec4 c;\n"
      "void main(){vec4 r=vec4(0.0);for(int i=0;i<3;i++){if(f)r+=vec4(1.0);}c=r;}\n";
   TASK_CHECK(expect_fail(kGlslTargetOpenGL, kGlslOptShaderFragment, v420));

   const char* cs =
      "#version 430 core\nlayout(local_size_x=8) in;\nuniform bool f;\n"
      "void main(){for(int i=0;i<3;i++){if(f){}}\n}\n";
   TASK_CHECK(expect_fail(kGlslTargetOpenGL, kGlslOptShaderCompute, cs));

   const char* es300 =
      "#version 300 es\nprecision highp float;\nprecision highp int;\n"
      "uniform bool f;out vec4 c;\n"
      "void main(){vec4 r=vec4(0.0);for(int i=0;i<3;i++){if(f)r+=vec4(1.0);}c=r;}\n";
   TASK_CHECK(expect_fail(kGlslTargetOpenGLES30, kGlslOptShaderFragment, es300));

   // Budget zero must produce all-zero stats even with the option on.
   glslopt_ctx* ctx = glslopt_initialize(kGlslTargetOpenGL);
   TASK_CHECK(ctx);
   glslopt_set_unswitch_budget(ctx, 0);
   glslopt_shader* s = glslopt_optimize(
      ctx, kGlslOptShaderFragment,
      "#version 330 core\nuniform bool f;out vec4 c;\n"
      "void main(){vec4 r=vec4(0.0);for(int i=0;i<3;i++){if(f)r+=vec4(1.0);}c=r;}\n",
      kGlslOptionUnswitchUniformLoops);
   TASK_CHECK(s && glslopt_get_status(s));
   const glslopt_loop_unswitch_stats* st = glslopt_shader_get_unswitch_stats(s);
   TASK_CHECK(st && st->loops_versioned == 0 && st->instructions_charged == 0 &&
              st->budget_rejections == 0);
   TASK_CHECK(glslopt_shader_get_unswitch_stats(nullptr) == nullptr);
   glslopt_shader_delete(s);
   glslopt_cleanup(ctx);
   return 0;
}

// ---------------------------------------------------------------------------
// ssa group
// ---------------------------------------------------------------------------

static int
case_ssa_multi_exit_phi_wiring(void)
{
   nir_shader* nir = test_nir_shader();
   nir_function_impl* impl = nir_shader_get_entrypoint(nir);
   nir_variable* uSw = add_uniform(nir, glsl_bool_type(), "uSwitch");
   nir_variable* uCnt = add_uniform(nir, glsl_int_type(), "uCount");
   nir_variable* outC = nir_variable_create(nir, nir_var_shader_out,
                                           glsl_vec4_type(), "color");
   nir_builder b = nir_builder_create(impl);
   b.cursor = nir_before_impl(impl);
   nir_loop* loop = build_multi_exit_loop(nir, impl, b, uSw, uCnt, outC);
   const int ifs_before = test_count_ifs(&loop->cf_node);
   index_and_validate(nir, "ssa multi-exit fixture");

   glslopt_loop_unswitch_stats st{};
   TASK_CHECK(glslopt_unswitch_uniform_loops(nir, 100000, &st));
   TASK_CHECK(st.loops_versioned == 1);
   nir_validate_shader(nir, "ssa multi-exit result");

   nir_if* wrapper = find_top_wrapper(impl);
   TASK_CHECK(wrapper);
   TASK_CHECK(!cf_node_inside_loop(&wrapper->cf_node));

   // The hoisted condition is defined in the block immediately before wrapper.
   nir_block* pre = nir_cf_node_as_block(nir_cf_node_prev(&wrapper->cf_node));
   TASK_CHECK(nir_def_block(wrapper->condition.ssa) == pre);

   nir_block* then_tail = nir_if_last_then_block(wrapper);
   nir_block* else_tail = nir_if_last_else_block(wrapper);
   TASK_CHECK(test_count_loops_in_list(&wrapper->then_list) == 1);
   TASK_CHECK(test_count_loops_in_list(&wrapper->else_list) == 1);

   nir_block* merge = nir_cf_node_as_block(nir_cf_node_next(&wrapper->cf_node));
   unsigned merge_phis = 0;
   nir_phi_instr* mq = nullptr;
   nir_foreach_phi(phi, merge) {
      ++merge_phis;
      mq = phi;
   }
   TASK_CHECK(merge_phis == 1 && mq);
   unsigned srcs = 0;
   nir_foreach_phi_src(ps, mq) {
      ++srcs;
      TASK_CHECK(ps->pred == then_tail || ps->pred == else_tail);
      TASK_CHECK(nir_def_is_phi(ps->src.ssa)); // cloned LCSSA exit phi
   }
   TASK_CHECK(srcs == 2);

   // The post-loop store in the merge block consumes the merged live-out.
   bool store_found = false;
   nir_foreach_instr(instr, merge) {
      if (instr->type == nir_instr_type_intrinsic &&
          nir_instr_as_intrinsic(instr)->intrinsic == nir_intrinsic_store_deref) {
         store_found = true;
         nir_intrinsic_instr* store = nir_instr_as_intrinsic(instr);
         TASK_CHECK(cone_contains_def(store->src[1].ssa, &mq->def));
      }
   }
   TASK_CHECK(store_found);

   // The candidate if was removed from each specialized clone: each clone now
   // has exactly (original if count - 1) if nodes.
   nir_loop* lt = nullptr;
   nir_loop* lf = nullptr;
   foreach_list_typed(nir_cf_node, cf, node, &wrapper->then_list)
      if (cf->type == nir_cf_node_loop && !lt) lt = nir_cf_node_as_loop(cf);
   foreach_list_typed(nir_cf_node, cf, node, &wrapper->else_list)
      if (cf->type == nir_cf_node_loop && !lf) lf = nir_cf_node_as_loop(cf);
   TASK_CHECK(lt && lf);
   TASK_CHECK(test_count_ifs(&lt->cf_node) == ifs_before - 1);
   TASK_CHECK(test_count_ifs(&lf->cf_node) == ifs_before - 1);
   return 0;
}

static int
case_ssa_continue_lowered(void)
{
   nir_shader* nir = test_nir_shader();
   nir_function_impl* impl = nir_shader_get_entrypoint(nir);
   nir_variable* uSw = add_uniform(nir, glsl_bool_type(), "uSwitch");
   nir_variable* uCnt = add_uniform(nir, glsl_int_type(), "uCount");
   nir_builder b = nir_builder_create(impl);
   b.cursor = nir_before_impl(impl);
   build_continue_loop(nir, impl, b, uSw, uCnt);

   TASK_CHECK(nir_lower_continue_constructs(nir));
   index_and_validate(nir, "ssa continue lowered fixture");
   bool has_continue_jump = false;
   nir_foreach_block(block, impl) {
      nir_foreach_instr(instr, block) {
         if (instr->type == nir_instr_type_jump &&
             nir_instr_as_jump(instr)->type == nir_jump_continue)
            has_continue_jump = true;
      }
   }
   TASK_CHECK(!has_continue_jump);

   glslopt_loop_unswitch_stats st{};
   TASK_CHECK(glslopt_unswitch_uniform_loops(nir, 100000, &st));
   TASK_CHECK(st.loops_versioned == 1);
   nir_validate_shader(nir, "ssa continue result");

   nir_if* wrapper = find_top_wrapper(impl);
   TASK_CHECK(wrapper);
   TASK_CHECK(test_count_loops_in_list(&wrapper->then_list) == 1);
   TASK_CHECK(test_count_loops_in_list(&wrapper->else_list) == 1);
   // The lowered conditional-continue guard and the loop exit ifs survive in
   // both clones; the candidate uniform if is the only one removed.
   unsigned ifs_in_clone = 0;
   foreach_list_typed(nir_cf_node, cf, node, &wrapper->then_list)
      if (cf->type == nir_cf_node_loop)
         ifs_in_clone = (unsigned)test_count_ifs(cf);
   TASK_CHECK(ifs_in_clone >= 2);
   return 0;
}

static int
case_ssa_hoisted_condition_is_uniform_load(void)
{
   nir_shader* nir = test_nir_shader();
   nir_function_impl* impl = nir_shader_get_entrypoint(nir);
   nir_variable* uSw = add_uniform(nir, glsl_bool_type(), "uSwitch");
   nir_variable* uCnt = add_uniform(nir, glsl_int_type(), "uCount");
   nir_builder b = nir_builder_create(impl);
   b.cursor = nir_before_impl(impl);
   build_counted_loop(nir, impl, b, uSw, uCnt, nullptr);
   index_and_validate(nir, "ssa hoist fixture");

   glslopt_loop_unswitch_stats st{};
   TASK_CHECK(glslopt_unswitch_uniform_loops(nir, 100000, &st));
   nir_validate_shader(nir, "ssa hoist result");

   nir_if* wrapper = find_top_wrapper(impl);
   TASK_CHECK(wrapper);
   nir_instr* ci = nir_def_instr(wrapper->condition.ssa);
   TASK_CHECK(ci->type == nir_instr_type_intrinsic);
   nir_intrinsic_instr* load = nir_instr_as_intrinsic(ci);
   TASK_CHECK(load->intrinsic == nir_intrinsic_load_deref);
   nir_deref_instr* d = nir_src_as_deref(load->src[0]);
   TASK_CHECK(d && d->deref_type == nir_deref_type_var && d->var == uSw);
   // The wrapper sits where the original loop was: exactly two loops remain.
   TASK_CHECK(test_count_loops(impl) == 2);
   return 0;
}

static int
case_ssa_repeat_run_stable(void)
{
   nir_shader* nir = test_nir_shader();
   nir_function_impl* impl = nir_shader_get_entrypoint(nir);
   nir_variable* uSw = add_uniform(nir, glsl_bool_type(), "uSwitch");
   nir_variable* uCnt = add_uniform(nir, glsl_int_type(), "uCount");
   nir_builder b = nir_builder_create(impl);
   b.cursor = nir_before_impl(impl);
   build_counted_loop(nir, impl, b, uSw, uCnt, nullptr);
   index_and_validate(nir, "ssa repeat fixture");

   glslopt_loop_unswitch_stats st1{};
   TASK_CHECK(glslopt_unswitch_uniform_loops(nir, 100000, &st1));
   nir_validate_shader(nir, "ssa repeat first");
   TASK_CHECK(find_top_wrapper(impl) != nullptr);

   glslopt_loop_unswitch_stats st2{};
   TASK_CHECK(!glslopt_unswitch_uniform_loops(nir, 100000, &st2));
   TASK_CHECK(st2.loops_versioned == 0);
   nir_validate_shader(nir, "ssa repeat second");
   TASK_CHECK(find_top_wrapper(impl) != nullptr);
   TASK_CHECK(test_count_loops(impl) == 2);
   return 0;
}

// ---------------------------------------------------------------------------
// execution group: real GLSL -> library -> emitted GLSL -> CPU bridge
// ---------------------------------------------------------------------------

static const char* kRich430 = R"GLSL(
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

static const char* kTexture330 = R"GLSL(
#version 330 core
uniform bool glossy;
uniform int count;
uniform vec2 stepUV;
uniform sampler2D atlas;
in vec2 uv;
out vec4 color;
void main(){
  vec4 total=vec4(0.0);
  for(int i=0;i<count;++i){
    if(glossy) total+=texture(atlas, uv+float(i)*stepUV);
    else total+=vec4(float(i)*0.25,0.125,0.5,1.0);
  }
  color=total;
}
)GLSL";

static const char* kDiscard330 = R"GLSL(
#version 330 core
uniform bool kill;
uniform int n;
out vec4 color;
void main() {
  vec4 c = vec4(0.0);
  for (int i = 0; i < n; ++i) {
    if (kill) {
      c += vec4(1.0, 0.0, 0.0, 1.0);
      if (i == 0) discard;
    } else {
      c += vec4(0.1, 0.2, 0.3, 1.0);
    }
  }
  color = c;
}
)GLSL";

static const char* kVertexTex330 = R"GLSL(
#version 330 core
uniform bool enable;
uniform int count;
uniform sampler2D tex;
in vec2 uv;
out vec4 vColor;
void main() {
  vec4 acc = vec4(0.0);
  for (int i = 0; i < count; ++i) {
    if (enable) acc += texture(tex, uv + vec2(float(i)) * 0.01);
    else acc += vec4(float(i) * 0.1, 0.5, 0.25, 1.0);
  }
  vColor = acc;
  gl_Position = vec4(0.0, 0.0, 0.0, 1.0);
}
)GLSL";

struct CompiledPair {
   glslopt_ctx* ctx = nullptr;
   glslopt_shader* ordinary = nullptr;
   glslopt_shader* unswitched = nullptr;
   std::string ordinaryGL;
   std::string unswitchedGL;
   const glslopt_loop_unswitch_stats* stats = nullptr;
};

static bool
compile_pair(const char* src, glslopt_target target, glslopt_shader_type stage,
             unsigned budget, CompiledPair& out, std::string& log)
{
   out.ctx = glslopt_initialize(target);
   if (!out.ctx) { log = "no context"; return false; }
   glslopt_set_max_unroll_iterations(out.ctx, 0);
   out.ordinary = glslopt_optimize(out.ctx, stage, src, 0);
   if (!out.ordinary || !glslopt_get_status(out.ordinary)) {
      log = out.ordinary ? glslopt_get_log(out.ordinary) : "null ordinary";
      return false;
   }
   out.ordinaryGL = glslopt_get_output(out.ordinary);
   glslopt_set_unswitch_budget(out.ctx, budget);
   out.unswitched = glslopt_optimize(out.ctx, stage, src,
                                     kGlslOptionUnswitchUniformLoops);
   if (!out.unswitched || !glslopt_get_status(out.unswitched)) {
      log = out.unswitched ? glslopt_get_log(out.unswitched) : "null unswitched";
      return false;
   }
   out.unswitchedGL = glslopt_get_output(out.unswitched);
   out.stats = glslopt_shader_get_unswitch_stats(out.unswitched);
   return true;
}

static void
free_pair(CompiledPair& p)
{
   if (p.ordinary) glslopt_shader_delete(p.ordinary);
   if (p.unswitched) glslopt_shader_delete(p.unswitched);
   if (p.ctx) glslopt_cleanup(p.ctx);
}

static int
check_row_pair(const std::string& ordGL, const std::string& uniGL,
               const unswitch_bridge::BridgeData& d)
{
   auto a = unswitch_bridge::execute_glsl(ordGL, d);
   auto b = unswitch_bridge::execute_glsl(uniGL, d);
   TASK_CHECK(a.ok);
   TASK_CHECK(b.ok);
   if (!a.ok || !b.ok)
      std::fprintf(stderr, "bridge error ord=%s uni=%s\n", a.error.c_str(),
                   b.error.c_str());
   TASK_CHECK(unswitch_bridge::color_close(a.color, b.color));
   TASK_CHECK(a.iterations == b.iterations);
   TASK_CHECK(a.discarded == b.discarded);
   TASK_CHECK(a.writes.size() == b.writes.size());
   for (size_t i = 0; i < a.writes.size(); ++i) {
      TASK_CHECK(a.writes[i].index == b.writes[i].index);
      TASK_CHECK(a.writes[i].value == b.writes[i].value);
   }
   TASK_CHECK(a.texCalls.size() == b.texCalls.size());
   for (size_t i = 0; i < a.texCalls.size(); ++i) {
      TASK_CHECK(std::fabs(a.texCalls[i].x - b.texCalls[i].x) < 1e-9);
      TASK_CHECK(std::fabs(a.texCalls[i].y - b.texCalls[i].y) < 1e-9);
   }
   return 0;
}

static int
case_execution_rich_sample_bridge(void)
{
   CompiledPair p;
   std::string log;
   TASK_CHECK(compile_pair(kRich430, kGlslTargetOpenGL, kGlslOptShaderFragment,
                           100000, p, log));
   TASK_CHECK(p.stats && p.stats->loops_versioned == 1);
   // The uniform switch becomes the single outer wrapper; the candidate if is
   // gone from inside the two specialized loops.
   {
      unsigned sw_ifs = 0, pos = 0;
      const std::string& t = p.unswitchedGL;
      while (true) {
         size_t f = t.find("if (useTex)", pos);
         if (f == std::string::npos)
            break;
         ++sw_ifs;
         pos = (unsigned)f + 1;
      }
      TASK_CHECK(sw_ifs == 1);
   }
   TASK_CHECK(p.unswitchedGL.find("for (") != std::string::npos);
   // The unswitched text must contain two loop versions.
   size_t for_count = 0, pos = 0;
   while ((pos = p.unswitchedGL.find("for (", pos)) != std::string::npos) {
      ++for_count;
      pos += 4;
   }
   TASK_CHECK(for_count == 2);

   struct Row { unswitch_bridge::BridgeData d; const char* name; };
   std::vector<Row> rows;
   { unswitch_bridge::BridgeData d; d.flag = false; d.iters = 0; rows.push_back({d, "zero"}); }
   { unswitch_bridge::BridgeData d; d.flag = false; d.iters = 1; rows.push_back({d, "one"}); }
   { unswitch_bridge::BridgeData d; d.flag = false; d.iters = 5; d.breakAt = 2; rows.push_back({d, "break"}); }
   { unswitch_bridge::BridgeData d; d.flag = true; d.iters = 4; d.continueAt = 1; rows.push_back({d, "continue"}); }
   { unswitch_bridge::BridgeData d; d.flag = true; d.iters = 3; rows.push_back({d, "tex3"}); }
   { unswitch_bridge::BridgeData d; d.flag = false; d.iters = 6; d.continueAt = 3; rows.push_back({d, "continue2"}); }

   for (const Row& r : rows)
      TASK_CHECK(check_row_pair(p.ordinaryGL, p.unswitchedGL, r.d) == 0);

   // Exact spot check of the continue+texture row against the deterministic
   // CPU texture callback and the emitted program's arithmetic.
   unswitch_bridge::BridgeData d;
   d.flag = true;
   d.iters = 4;
   d.continueAt = 1;
   auto run = unswitch_bridge::execute_glsl(p.unswitchedGL, d);
   TASK_CHECK(run.ok);
   TASK_CHECK(unswitch_bridge::color_close(
      run.color, unswitch_bridge::Vec4(1.825, 1.4375, 2.25, 3.0)));
   TASK_CHECK(run.texCalls.size() == 3);
   TASK_CHECK(run.writes.size() == 4);
   const int64_t expect_idx[4] = {0, 1, 2, 3};
   const int64_t expect_val[4] = {0, 2, 3, 999};
   for (int i = 0; i < 4; ++i) {
      TASK_CHECK(run.writes[i].index == expect_idx[i]);
      TASK_CHECK(run.writes[i].value == expect_val[i]);
   }
   free_pair(p);
   return 0;
}

static int
case_execution_switch_texture_rows(void)
{
   CompiledPair p;
   std::string log;
   TASK_CHECK(compile_pair(kTexture330, kGlslTargetOpenGL, kGlslOptShaderFragment,
                           100000, p, log));
   TASK_CHECK(p.stats && p.stats->loops_versioned == 1);
   unsigned rows = 0;
   for (int flag = 0; flag <= 1; ++flag) {
      for (long iters : {0L, 1L, 3L}) {
         unswitch_bridge::BridgeData d;
         d.flag = flag != 0;
         d.iters = iters;
         TASK_CHECK(check_row_pair(p.ordinaryGL, p.unswitchedGL, d) == 0);
         ++rows;
      }
   }
   TASK_CHECK(rows == 6);
   // The texture branch really calls the CPU callback with recorded coords.
   unswitch_bridge::BridgeData d;
   d.flag = true;
   d.iters = 3;
   auto run = unswitch_bridge::execute_glsl(p.unswitchedGL, d);
   TASK_CHECK(run.ok);
   TASK_CHECK(run.texCalls.size() == 3);
   TASK_CHECK(std::fabs(run.texCalls[0].x - 0.25) < 1e-9);
   TASK_CHECK(std::fabs(run.texCalls[0].y - 0.5) < 1e-9);
   free_pair(p);
   return 0;
}

static int
case_execution_discard_rows(void)
{
   CompiledPair p;
   std::string log;
   TASK_CHECK(compile_pair(kDiscard330, kGlslTargetOpenGL, kGlslOptShaderFragment,
                           100000, p, log));
   TASK_CHECK(p.stats && p.stats->loops_versioned == 1);
   for (int kill = 0; kill <= 1; ++kill) {
      for (long n : {0L, 1L, 3L}) {
         unswitch_bridge::BridgeData d;
         d.flag = kill != 0;
         d.iters = n;
         auto a = unswitch_bridge::execute_glsl(p.ordinaryGL, d);
         auto b = unswitch_bridge::execute_glsl(p.unswitchedGL, d);
         TASK_CHECK(a.ok && b.ok);
         TASK_CHECK(a.discarded == b.discarded);
         TASK_CHECK(unswitch_bridge::color_close(a.color, b.color));
         if (kill && n >= 1)
            TASK_CHECK(b.discarded);
         if (!kill || n == 0)
            TASK_CHECK(!b.discarded);
      }
   }
   free_pair(p);
   return 0;
}

static int
case_execution_metal_and_recompile(void)
{
   // Metal output from the same IR transformation.
   glslopt_ctx* mctx = glslopt_initialize(kGlslTargetMetal);
   TASK_CHECK(mctx);
   glslopt_set_max_unroll_iterations(mctx, 0);
   glslopt_set_unswitch_budget(mctx, 100000);
   glslopt_shader* metal = glslopt_optimize(mctx, kGlslOptShaderFragment, kRich430,
                                            kGlslOptionUnswitchUniformLoops);
   TASK_CHECK(metal && glslopt_get_status(metal));
   const char* metalText = glslopt_get_output(metal);
   TASK_CHECK(std::strstr(metalText, "fragment ") != nullptr);
   TASK_CHECK(std::strstr(metalText, "if (_mtl_u.useTex)") != nullptr);
   unsigned fors = 0, pos = 0;
   while (true) {
      const char* f = std::strstr(metalText + pos, "for (");
      if (!f)
         break;
      ++fors;
      pos = (unsigned)(f - metalText) + 4;
   }
   TASK_CHECK(fors >= 2);
   const glslopt_loop_unswitch_stats* mst = glslopt_shader_get_unswitch_stats(metal);
   TASK_CHECK(mst && mst->loops_versioned == 1);
   glslopt_shader_delete(metal);
   glslopt_cleanup(mctx);

   // The optimized GLSL is accepted by the library again.
   CompiledPair p;
   std::string log;
   TASK_CHECK(compile_pair(kTexture330, kGlslTargetOpenGL, kGlslOptShaderFragment,
                           100000, p, log));
   glslopt_ctx* rctx = glslopt_initialize(kGlslTargetOpenGL);
   TASK_CHECK(rctx);
   glslopt_set_max_unroll_iterations(rctx, 0);
   glslopt_shader* re = glslopt_optimize(rctx, kGlslOptShaderFragment,
                                         p.unswitchedGL.c_str(), 0);
   TASK_CHECK(re && glslopt_get_status(re));
   TASK_CHECK(glslopt_shader_get_texture_count(re) == 1);
   glslopt_shader_delete(re);
   glslopt_cleanup(rctx);
   free_pair(p);
   return 0;
}

static int
case_execution_vertex_scope(void)
{
   CompiledPair p;
   std::string log;
   TASK_CHECK(compile_pair(kVertexTex330, kGlslTargetOpenGL, kGlslOptShaderVertex,
                           100000, p, log));
   TASK_CHECK(p.stats && p.stats->loops_versioned == 1);
   TASK_CHECK(p.unswitchedGL.find("gl_Position") != std::string::npos);
   unsigned fors = 0, pos = 0;
   while (true) {
      const char* f = std::strstr(p.unswitchedGL.c_str() + pos, "for (");
      if (!f)
         break;
      ++fors;
      pos = (unsigned)(f - p.unswitchedGL.c_str()) + 4;
   }
   TASK_CHECK(fors == 2);
   // The bridge can also execute the vertex arithmetic subset if fed the same
   // emitted body through a fragment-style run is not required; just ensure the
   // ordinary vertex output retained the loop too.
   TASK_CHECK(p.ordinaryGL.find("for (") != std::string::npos);
   free_pair(p);
   return 0;
}

// ---------------------------------------------------------------------------
// task table
// ---------------------------------------------------------------------------

const struct task_case task_cases[] = {
   {"eligibility", "budget_exact_and_one_short", case_elig_budget_exact_and_one_short},
   {"eligibility", "two_sibling_loops_full_budget", case_elig_two_sibling_loops_full},
   {"eligibility", "sibling_budget_short_second", case_elig_sibling_budget_short_second},
   {"eligibility", "nested_loops_inner_first", case_elig_nested_loops_inner_first},
   {"eligibility", "repeated_pass", case_elig_repeated_pass},
   {"eligibility", "uniform_but_loop_variant_induction", case_elig_loop_variant_induction},
   {"eligibility", "fixed_varying_input", case_elig_fixed_varying_input},
   {"eligibility", "storage_read_rejected", case_elig_storage_read_rejected},
   {"eligibility", "uniform_vector_const_and_dynamic_index", case_elig_uniform_vector_index_rules},
   {"eligibility", "option_scope_gate_and_zero_budget", case_elig_option_scope_gate},

   {"ssa", "multi_exit_phi_wiring", case_ssa_multi_exit_phi_wiring},
   {"ssa", "continue_lowered_structure", case_ssa_continue_lowered},
   {"ssa", "hoisted_condition_is_uniform_load", case_ssa_hoisted_condition_is_uniform_load},
   {"ssa", "repeat_run_stable", case_ssa_repeat_run_stable},

   {"execution", "rich_ssbo_break_continue_texture", case_execution_rich_sample_bridge},
   {"execution", "switch_values_texture_rows", case_execution_switch_texture_rows},
   {"execution", "discard_rows", case_execution_discard_rows},
   {"execution", "metal_result_and_recompile", case_execution_metal_and_recompile},
   {"execution", "vertex_scope", case_execution_vertex_scope},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
