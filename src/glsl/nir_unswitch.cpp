// Optional uniform-invariant loop unswitching on real NIR.
//
// See nir_unswitch.h for the contract. The transform is a structured-CF
// duplication: a safe uniform-invariant condition slice is copied to the loop
// preheader, the original loop is replaced by an if on that condition with two
// independent clones, and each clone has its candidate if specialized to the
// surviving branch. Loop exit values are merged with fresh phis after the
// wrapper; the CFG is rebuilt and SSA indices/dominance metadata recomputed.

#include "nir_unswitch.h"

#include "compiler/nir/nir_control_flow.h"
#include "compiler/nir/nir_control_flow_private.h"
#include "compiler/nir/nir_deref.h"
#include "util/hash_table.h"

#include <algorithm>
#include <functional>
#include <unordered_set>
#include <vector>

namespace {

// ---------------------------------------------------------------------------
// small CF helpers
// ---------------------------------------------------------------------------

bool
block_in_loop(const nir_block* block, const nir_loop* loop)
{
   for (const nir_cf_node* n = &block->cf_node; n; n = n->parent) {
      if (n == &loop->cf_node)
         return true;
   }
   return false;
}

unsigned
container_index_bound(const glsl_type* type)
{
   if (glsl_type_is_array(type))
      return glsl_get_length(type); // 0 for an unsized runtime array
   if (glsl_type_is_vector(type))
      return glsl_get_vector_elements(type);
   if (glsl_type_is_matrix(type))
      return glsl_get_matrix_columns(type);
   return 0;
}

// A deref chain is an allowed uniform read only when every index is a static
// constant provably inside the declared container bounds and the root variable
// is an ordinary uniform or a UBO member.
bool
check_uniform_deref(nir_deref_instr* d)
{
   nir_deref_instr* cur = d;
   while (cur) {
      switch (cur->deref_type) {
      case nir_deref_type_var: {
         const nir_variable* v = cur->var;
         return v && (v->data.mode == nir_var_uniform || v->data.mode == nir_var_mem_ubo);
      }
      case nir_deref_type_struct: {
         nir_deref_instr* p = nir_deref_instr_parent(cur);
         if (!p || cur->strct.index >= glsl_get_length(p->type))
            return false;
         cur = p;
         break;
      }
      case nir_deref_type_array: {
         nir_deref_instr* p = nir_deref_instr_parent(cur);
         if (!p || !nir_src_is_const(cur->arr.index))
            return false;
         unsigned bound = container_index_bound(p->type);
         uint64_t idx = nir_src_as_uint(cur->arr.index);
         if (bound == 0 || idx >= bound)
            return false;
         cur = p;
         break;
      }
      default:
         // wildcard / pointer-as-array indices cannot be proven bounded.
         return false;
      }
   }
   return false;
}

// Operations that may be copied to the preheader. Everything here is pure and
// side-effect free; float arithmetic (other than compares) and division are
// deliberately excluded.
bool
copyable_alu_op(nir_op op)
{
   switch (op) {
   case nir_op_mov:
   case nir_op_vec2:
   case nir_op_vec3:
   case nir_op_vec4:
   case nir_op_iand:
   case nir_op_ior:
   case nir_op_ixor:
   case nir_op_inot:
   case nir_op_iadd:
   case nir_op_isub:
   case nir_op_imul:
   case nir_op_ieq:
   case nir_op_ine:
   case nir_op_ilt:
   case nir_op_ige:
   case nir_op_slt:
   case nir_op_sge:
   case nir_op_seq:
   case nir_op_sne:
   case nir_op_ult:
   case nir_op_uge:
   case nir_op_feq:
   case nir_op_fge:
   case nir_op_flt:
   case nir_op_fneo:
   case nir_op_fneu:
      return true;
   default:
      return false;
   }
}

unsigned
count_loop_instructions(nir_loop* loop)
{
   unsigned count = 0;
   nir_foreach_block_in_cf_node(block, &loop->cf_node) {
      nir_foreach_instr(instr, block)
         ++count;
   }
   return count;
}

struct LoopEntry {
   nir_loop* loop;
   unsigned depth;
   unsigned preorder;
};

// Snapshot all loops of the entry point in structural preorder, recording
// nesting depth. The queue is fixed for the whole pass: clones are never added.
void
collect_loops(const struct exec_list* list, unsigned depth, unsigned& order,
              std::vector<LoopEntry>& out)
{
   foreach_list_typed(nir_cf_node, cf, node, const_cast<struct exec_list*>(list)) {
      switch (cf->type) {
      case nir_cf_node_block:
         break;
      case nir_cf_node_if: {
         nir_if* nif = nir_cf_node_as_if(cf);
         collect_loops(&nif->then_list, depth, order, out);
         collect_loops(&nif->else_list, depth, order, out);
         break;
      }
      case nir_cf_node_loop: {
         nir_loop* loop = nir_cf_node_as_loop(cf);
         out.push_back({loop, depth, order++});
         collect_loops(&loop->body, depth + 1, order, out);
         collect_loops(&loop->continue_list, depth + 1, order, out);
         break;
      }
      default:
         break;
      }
   }
}

// ---------------------------------------------------------------------------
// Condition dependency cone / eligibility
// ---------------------------------------------------------------------------

struct CandidateAnalysis {
   bool eligible = false;
   const char* reject_reason = nullptr;
   std::vector<nir_instr*> cone;          // every instruction in the def cone
   std::unordered_set<nir_instr*> cone_set;
   std::vector<nir_instr*> copy_set;      // cone instructions inside the loop
   nir_instr* root_instr = nullptr;
};

struct ConeBuildState {
   std::vector<nir_instr*> queue;
   std::unordered_set<nir_instr*> visited;
};

static bool
cone_enqueue_src(nir_src* src, void* data)
{
   ConeBuildState* st = static_cast<ConeBuildState*>(data);
   if (src->ssa) {
      nir_instr* di = nir_def_instr(src->ssa);
      if (st->visited.insert(di).second)
         st->queue.push_back(di);
   }
   return true;
}

// Classify one cone instruction. Returns false (with a reason) when the
// condition may not be unswitched. Instructions outside the loop are referenced
// directly and are not moved; only the inside-loop slice is restricted to the
// safe copyable vocabulary.
bool
classify_cone_instr(nir_instr* in, nir_loop* loop, CandidateAnalysis& a)
{
   const bool inside = block_in_loop(in->block, loop);

   switch (in->type) {
   case nir_instr_type_load_const:
      if (inside)
         a.copy_set.push_back(in);
      return true;

   case nir_instr_type_undef:
      a.reject_reason = "undef condition dependency";
      return false;

   case nir_instr_type_phi:
      // Loop header phis (induction variables etc.) and merge phis are
      // iteration/control dependent.
      a.reject_reason = "phi in condition cone";
      return false;

   case nir_instr_type_tex:
      a.reject_reason = "texture read in condition";
      return false;

   case nir_instr_type_call:
      a.reject_reason = "call in condition";
      return false;

   case nir_instr_type_deref: {
      nir_deref_instr* d = nir_instr_as_deref(in);
      if (!check_uniform_deref(d)) {
         a.reject_reason = "deref is not a bounded uniform read";
         return false;
      }
      if (inside)
         a.copy_set.push_back(in);
      return true;
   }

   case nir_instr_type_intrinsic: {
      nir_intrinsic_instr* intr = nir_instr_as_intrinsic(in);
      if (intr->intrinsic == nir_intrinsic_load_deref) {
         nir_deref_instr* d = nir_src_as_deref(intr->src[0]);
         if (!d || !check_uniform_deref(d)) {
            a.reject_reason = "non-uniform or unbounded storage load in condition";
            return false;
         }
         if (inside)
            a.copy_set.push_back(in);
         return true;
      }
      // Precision markers are pure identity wrappers inserted by this pipeline.
      if (intr->intrinsic == nir_intrinsic_glslopt_precision) {
         if (inside)
            a.copy_set.push_back(in);
         return true;
      }
      a.reject_reason = "unsupported intrinsic in condition";
      return false;
   }

   case nir_instr_type_alu: {
      nir_alu_instr* alu = nir_instr_as_alu(in);
      if (inside && !copyable_alu_op(alu->op)) {
         a.reject_reason = "non-copyable ALU op in loop condition";
         return false;
      }
      if (inside)
         a.copy_set.push_back(in);
      return true;
   }

   default:
      a.reject_reason = "unsupported instruction in condition";
      return false;
   }
}

bool
analyze_candidate(nir_if* nif, nir_loop* loop, CandidateAnalysis& a)
{
   nir_def* root = nif->condition.ssa;
   if (!root) {
      a.reject_reason = "if without condition";
      return false;
   }
   a.root_instr = nir_def_instr(root);

   ConeBuildState st;
   st.visited.insert(a.root_instr);
   st.queue.push_back(a.root_instr);

   while (!st.queue.empty()) {
      nir_instr* in = st.queue.front();
      st.queue.erase(st.queue.begin());
      a.cone.push_back(in);
      a.cone_set.insert(in);

      if (!classify_cone_instr(in, loop, a))
         return false;

      nir_foreach_src(in, cone_enqueue_src, &st);
   }

   a.eligible = true;
   return true;
}

// Preorder traversal of a loop body for candidate selection. Nested loops are
// opaque: their interiors are never searched. Returns the first qualifying if.
nir_if*
find_candidate_if(nir_loop* loop, CandidateAnalysis& chosen)
{
   std::function<nir_if*(struct exec_list*)> walk = [&](struct exec_list* list) -> nir_if* {
      foreach_list_typed(nir_cf_node, cf, node, list) {
         if (cf->type == nir_cf_node_if) {
            nir_if* nif = nir_cf_node_as_if(cf);
            CandidateAnalysis analysis;
            if (analyze_candidate(nif, loop, analysis)) {
               chosen = std::move(analysis);
               return nif;
            }
            nir_if* inner = walk(&nif->then_list);
            if (inner)
               return inner;
            inner = walk(&nif->else_list);
            if (inner)
               return inner;
         } else if (cf->type == nir_cf_node_loop) {
            // Do not descend into internal loops.
            continue;
         }
      }
      return nullptr;
   };
   return walk(&loop->body);
}

// Find the clone of a candidate if inside a cloned loop by matching its
// (possibly remapped) condition definition.
nir_if*
find_cloned_if(nir_loop* clone, nir_def* wanted_cond)
{
   nir_if* result = nullptr;
   std::function<void(struct exec_list*)> walk = [&](struct exec_list* list) {
      foreach_list_typed(nir_cf_node, cf, node, list) {
         if (result)
            return;
         if (cf->type == nir_cf_node_if) {
            nir_if* nif = nir_cf_node_as_if(cf);
            if (nif->condition.ssa == wanted_cond) {
               result = nif;
               return;
            }
            walk(&nif->then_list);
            walk(&nif->else_list);
         } else if (cf->type == nir_cf_node_loop) {
            continue;
         }
      }
   };
   walk(&clone->body);
   return result;
}

// ---------------------------------------------------------------------------
// Candidate if specialization (same operation as nir_opt_dead_cf's
// opt_constant_if, but driven by the known unswitch side).
// ---------------------------------------------------------------------------

void
specialize_candidate_if(nir_if* nif, bool take_then)
{
   nir_block* last_keep = take_then ? nir_if_last_then_block(nif)
                                   : nir_if_last_else_block(nif);

   if (nir_block_ends_in_jump(last_keep)) {
      // The kept leg terminates the block, so everything after the if in this
      // list is unreachable in this version.
      nir_remove_after_cf_node(&nif->cf_node);
   } else {
      nir_block* after = nir_cf_node_as_block(nir_cf_node_next(&nif->cf_node));
      nir_foreach_phi_safe(phi, after) {
         nir_def* replacement = nullptr;
         nir_foreach_phi_src(ps, phi) {
            if (ps->pred == last_keep) {
               replacement = ps->src.ssa;
               break;
            }
         }
         // The merge phi must have a source from the surviving leg.
         assert(replacement);
         if (replacement)
            nir_def_replace(&phi->def, replacement);
      }
   }

   struct exec_list* keep_list = take_then ? &nif->then_list : &nif->else_list;
   nir_cf_list branch;
   nir_cf_list_extract(&branch, keep_list);
   nir_cf_reinsert(&branch, nir_after_cf_node(&nif->cf_node));
   nir_cf_node_remove(&nif->cf_node);
}

// ---------------------------------------------------------------------------
// CFG reconstruction from the structured CF tree. Cloning does not duplicate
// block successor/predecessor links, so rebuild them once after all edits.
// ---------------------------------------------------------------------------

void
cfg_link(nir_block* pred, nir_block* succ0, nir_block* succ1)
{
   pred->successors[0] = succ0;
   pred->successors[1] = succ1;
   if (succ0)
      nir_block_add_pred(succ0, pred);
   if (succ1)
      nir_block_add_pred(succ1, pred);
}

nir_loop*
nearest_enclosing_loop(nir_block* block)
{
   for (nir_cf_node* n = block->cf_node.parent; n; n = n->parent) {
      if (n->type == nir_cf_node_loop)
         return nir_cf_node_as_loop(n);
   }
   return nullptr;
}

void
rebuild_cfg(nir_function_impl* impl)
{
   nir_foreach_block(block, impl) {
      block->successors[0] = block->successors[1] = nullptr;
      util_dynarray_clear(&block->predecessors);
   }
   // The synthetic end block is not part of the CF tree walk above.
   impl->end_block->successors[0] = impl->end_block->successors[1] = nullptr;
   util_dynarray_clear(&impl->end_block->predecessors);

   nir_foreach_block(block, impl) {
      nir_instr* last = nir_block_last_instr(block);
      nir_jump_instr* jump = (last && last->type == nir_instr_type_jump)
                                ? nir_instr_as_jump(last) : nullptr;

      if (jump) {
         switch (jump->type) {
         case nir_jump_return:
         case nir_jump_halt:
         case nir_jump_abort:
            cfg_link(block, impl->end_block, nullptr);
            break;
         case nir_jump_break: {
            nir_loop* loop = nearest_enclosing_loop(block);
            assert(loop);
            nir_block* after = nir_cf_node_as_block(nir_cf_node_next(&loop->cf_node));
            cfg_link(block, after, nullptr);
            break;
         }
         case nir_jump_continue: {
            nir_loop* loop = nearest_enclosing_loop(block);
            assert(loop);
            nir_block* cont = nir_loop_has_continue_construct(loop)
                                 ? nir_loop_first_continue_block(loop)
                                 : nir_loop_first_block(loop);
            cfg_link(block, cont, nullptr);
            break;
         }
         case nir_jump_goto:
            cfg_link(block, jump->target, nullptr);
            break;
         case nir_jump_goto_if:
            cfg_link(block, jump->else_target, jump->target);
            break;
         default:
            break;
         }
         continue;
      }

      nir_cf_node* next = nir_cf_node_next(&block->cf_node);
      if (next == nullptr) {
         nir_cf_node* parent = block->cf_node.parent;
         if (parent->type == nir_cf_node_function) {
            cfg_link(block, impl->end_block, nullptr);
         } else if (parent->type == nir_cf_node_if) {
            nir_block* after = nir_cf_node_as_block(nir_cf_node_next(parent));
            cfg_link(block, after, nullptr);
         } else {
            nir_loop* loop = nir_cf_node_as_loop(parent);
            if (nir_loop_has_continue_construct(loop) &&
                block != nir_loop_last_continue_block(loop)) {
               cfg_link(block, nir_loop_first_continue_block(loop), nullptr);
            } else {
               cfg_link(block, nir_loop_first_block(loop), nullptr);
            }
         }
      } else if (next->type == nir_cf_node_if) {
         nir_if* nif = nir_cf_node_as_if(next);
         cfg_link(block, nir_if_first_then_block(nif), nir_if_first_else_block(nif));
      } else if (next->type == nir_cf_node_loop) {
         nir_loop* loop = nir_cf_node_as_loop(next);
         cfg_link(block, nir_loop_first_block(loop), nullptr);
      } else {
         // Structured IR never has adjacent blocks; link defensively.
         cfg_link(block, nir_cf_node_as_block(next), nullptr);
      }
   }
}

// Pair the exit phi instructions of the original exit block with those of a
// cloned package exit block (clone preserves phi order).
std::vector<nir_phi_instr*>
block_phis(nir_block* block)
{
   std::vector<nir_phi_instr*> phis;
   nir_foreach_phi(phi, block)
      phis.push_back(phi);
   return phis;
}

nir_block*
cf_list_tail_block(nir_cf_list* list)
{
   nir_cf_node* tail = exec_node_data(nir_cf_node, exec_list_get_tail(&list->list), node);
   assert(tail->type == nir_cf_node_block);
   return nir_cf_node_as_block(tail);
}

} // namespace

// ---------------------------------------------------------------------------
// public entry
// ---------------------------------------------------------------------------

bool
glslopt_unswitch_uniform_loops(nir_shader* nir, unsigned budget,
                               glslopt_loop_unswitch_stats* stats)
{
   glslopt_loop_unswitch_stats zero{};
   if (stats)
      *stats = zero;
   if (!nir || budget == 0 || !stats)
      return false;

   nir_function_impl* impl = nir_shader_get_entrypoint(nir);
   if (!impl)
      return false;

   // Normalize the CFG links before analysis: the production pipeline keeps
   // them valid, but direct callers may construct IR with the CF tree and rely
   // on this pass (and the LCSSA canonicalization) to see consistent preds.
   rebuild_cfg(impl);
   impl->valid_metadata &= ~nir_metadata_block_index;
   nir_index_blocks(impl);

   std::vector<LoopEntry> loops;
   unsigned order = 0;
   collect_loops(&impl->body, 0, order, loops);

   // Inner loops first; same depth in structural preorder.
   std::stable_sort(loops.begin(), loops.end(),
                    [](const LoopEntry& a, const LoopEntry& b) {
                       if (a.depth != b.depth)
                          return a.depth > b.depth;
                       return a.preorder < b.preorder;
                    });

   bool changed = false;

   for (const LoopEntry& entry : loops) {
      nir_loop* loop = entry.loop;

      CandidateAnalysis analysis;
      nir_if* candidate = find_candidate_if(loop, analysis);
      if (!candidate)
         continue; // no eligible candidate: keep the original loop

      unsigned loop_instrs = count_loop_instructions(loop);
      unsigned slice_instrs = (unsigned)analysis.copy_set.size();
      unsigned cost = loop_instrs + slice_instrs;

      if (stats->instructions_charged + cost > budget) {
         ++stats->budget_rejections;
         continue; // whole candidate unchanged; inspect later original loops
      }

      // ---- charge and count the decision before mutating --------------
      stats->instructions_charged += cost;
      ++stats->loops_versioned;
      changed = true;

      // Canonicalize loop exits to LCSSA phis so every value defined in the
      // loop and used afterwards is represented by an exit phi. The merge
      // wiring below then covers header phis, multi-exit phis and direct
      // live-outs uniformly. At this pipeline stage continue constructs have
      // already been lowered, which nir_convert_loop_to_lcssa requires.
      impl->valid_metadata &= ~nir_metadata_block_index;
      nir_convert_loop_to_lcssa(loop);

      // ---- 1. Extract the loop package: [split preheader X, loop, exit
      //         phi block Y]. The returned cursor is the boundary in the
      //         old preheader block between pre-loop code and the merged
      //         post-loop code.
      nir_cf_list pkg;
      nir_cursor boundary =
         nir_cf_extract(&pkg, nir_before_cf_node(&loop->cf_node),
                        nir_after_cf_node(&loop->cf_node));

      nir_block* exit_block_orig = cf_list_tail_block(&pkg);
      std::vector<nir_phi_instr*> exit_phis_orig = block_phis(exit_block_orig);

      // ---- 2. Copy the safe condition slice to the preheader boundary --
      struct hash_table* slice_remap = _mesa_pointer_hash_table_create(NULL);
      nir_cursor slice_cur = boundary;
      nir_def* outer_cond = candidate->condition.ssa;

      if (!analysis.copy_set.empty()) {
         // Dependency-ordered clone of exactly the inside-loop slice: emit
         // every dependency before the instruction that uses it.
         std::vector<nir_instr*> ordered;
         std::unordered_set<nir_instr*> emitted;
         std::function<void(nir_instr*)> emit;
         emit = [&](nir_instr* in) {
            if (!analysis.cone_set.count(in) ||
                std::find(analysis.copy_set.begin(), analysis.copy_set.end(), in) ==
                    analysis.copy_set.end() ||
                emitted.count(in))
               return;
            emitted.insert(in);
            nir_foreach_src(in, [](nir_src* src, void* data) -> bool {
               auto* e = static_cast<std::function<void(nir_instr*)>*>(data);
               if (src->ssa)
                  (*e)(nir_def_instr(src->ssa));
               return true;
            }, &emit);
            ordered.push_back(in);
         };
         emit(analysis.root_instr);

         for (nir_instr* in : ordered) {
            nir_instr* ni = nir_instr_clone_deep(nir, in, slice_remap);
            nir_instr_insert(slice_cur, ni);
            slice_cur = nir_after_instr(ni);
         }

         struct hash_entry* e =
            _mesa_hash_table_search(slice_remap, nir_instr_def(analysis.root_instr));
         if (e)
            outer_cond = static_cast<nir_def*>(e->data);
      }
      _mesa_hash_table_destroy(slice_remap, NULL);

      // ---- 3. Build the wrapper if on the hoisted condition ------------
      nir_if* outer = nir_if_create(impl);
      outer->condition = nir_src_for_ssa(outer_cond);
      nir_cf_node_insert(slice_cur, &outer->cf_node);

      nir_block* merge_block = nir_cf_node_as_block(nir_cf_node_next(&outer->cf_node));

      // ---- 4. Clone the package twice ----------------------------------
      struct hash_table* remap_true = _mesa_pointer_hash_table_create(NULL);
      struct hash_table* remap_false = _mesa_pointer_hash_table_create(NULL);
      nir_cf_list pkg_true, pkg_false;
      nir_cf_list_clone(&pkg_true, &pkg, nullptr, remap_true);
      nir_cf_list_clone(&pkg_false, &pkg, nullptr, remap_false);

      nir_block* exit_true = cf_list_tail_block(&pkg_true);
      nir_block* exit_false = cf_list_tail_block(&pkg_false);
      std::vector<nir_phi_instr*> exit_phis_true = block_phis(exit_true);
      std::vector<nir_phi_instr*> exit_phis_false = block_phis(exit_false);

      // Locate the cloned candidate ifs and specialize them. The cloned
      // condition def is found through the clone remap when the root lived in
      // the package; otherwise the clone shares the external def.
      nir_def* wanted_true = candidate->condition.ssa;
      nir_def* wanted_false = candidate->condition.ssa;
      if (auto* e = _mesa_hash_table_search(remap_true, candidate->condition.ssa))
         wanted_true = static_cast<nir_def*>(e->data);
      if (auto* e = _mesa_hash_table_search(remap_false, candidate->condition.ssa))
         wanted_false = static_cast<nir_def*>(e->data);

      nir_loop* loop_true = nullptr;
      nir_loop* loop_false = nullptr;
      foreach_list_typed(nir_cf_node, cf, node, &pkg_true.list)
         if (cf->type == nir_cf_node_loop && !loop_true)
            loop_true = nir_cf_node_as_loop(cf);
      foreach_list_typed(nir_cf_node, cf, node, &pkg_false.list)
         if (cf->type == nir_cf_node_loop && !loop_false)
            loop_false = nir_cf_node_as_loop(cf);

      nir_if* cand_true = loop_true ? find_cloned_if(loop_true, wanted_true) : nullptr;
      nir_if* cand_false = loop_false ? find_cloned_if(loop_false, wanted_false) : nullptr;
      assert(cand_true && cand_false);
      if (cand_true)
         specialize_candidate_if(cand_true, true);
      if (cand_false)
         specialize_candidate_if(cand_false, false);

      // ---- 5. Place the two packages into the wrapper branches ---------
      nir_cf_reinsert(&pkg_true, nir_before_cf_list(&outer->then_list));
      nir_cf_reinsert(&pkg_false, nir_before_cf_list(&outer->else_list));

      // Branch tail blocks are the cloned exit-phi blocks (or the placeholder
      // blocks if the package carried no exit phis).
      nir_block* true_tail = nir_if_last_then_block(outer);
      nir_block* false_tail = nir_if_last_else_block(outer);

      // ---- 6. Merge the two versions' loop exit values with fresh phis -
      assert(exit_phis_orig.size() == exit_phis_true.size());
      assert(exit_phis_orig.size() == exit_phis_false.size());
      for (size_t i = 0; i < exit_phis_orig.size(); ++i) {
         nir_phi_instr* qorig = exit_phis_orig[i];
         nir_phi_instr* qt = exit_phis_true[i];
         nir_phi_instr* qf = exit_phis_false[i];

         nir_phi_instr* mq = nir_phi_instr_create(nir);
         nir_def_init(&mq->instr, &mq->def, qorig->def.num_components,
                      qorig->def.bit_size);
         nir_phi_instr_add_src(mq, true_tail, &qt->def);
         nir_phi_instr_add_src(mq, false_tail, &qf->def);
         nir_instr_insert(nir_before_block(merge_block), &mq->instr);

         nir_def_rewrite_uses(&qorig->def, &mq->def);
      }

      // ---- 7. Discard the original package (original loop + old exit phis)
      nir_cf_delete(&pkg);

      _mesa_hash_table_destroy(remap_true, NULL);
      _mesa_hash_table_destroy(remap_false, NULL);
   }

   if (changed) {
      rebuild_cfg(impl);
      nir_progress(true, impl, nir_metadata_none);
      nir_index_blocks(impl);
      nir_index_ssa_defs(impl);
   }

   return changed;
}
