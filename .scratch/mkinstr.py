import re, sys
src=open('/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/src/fastcluster.cpp').read()
# instrument generic_linkage_vector (the Ward path) by inserting counters
# 1) add globals before template
marker='template <method_codes_vector method, typename t_dissimilarity>\nstatic void generic_linkage_vector(const t_index N,'
assert marker in src
glob='''static long long gv_init=0, gv_range=0, gv_nn2=0, gv_inval=0, gv_inval_rows=0, gv_range_rows=0, gv_nn2_rows=0;
static long long gv_range_max=0, gv_range_sum=0;
template <method_codes_vector method, typename t_dissimilarity>
static void generic_linkage_vector(const t_index N,'''
src=src.replace(marker,glob,1)
# init loop ward call
src=src.replace('''      case METHOD_VECTOR_WARD:
        tmp = dist.ward_initial(i,j);
        break;''','''      case METHOD_VECTOR_WARD:
        ++gv_init;
        tmp = dist.ward_initial(i,j);
        break;''',1)
# count range loop ward calls: locate ward block in vector function after "Update the distance matrix in the range (idx1, idx2)."
pat='''      for ( ; j<idx2; j=active_nodes.succ[j]) {
        t_float const tmp = dist.ward(j, idx2);'''
rep='''      for ( ; j<idx2; j=active_nodes.succ[j]) {
        ++gv_range; ++gv_range_rows;
        t_float const tmp = dist.ward(j, idx2);'''
assert pat in src
src=src.replace(pat,rep,1)
pat2='''        n_nghbr[idx2] = j = active_nodes.succ[idx2]; // exists, maximally N-1
        min = dist.ward(idx2,j);
        for (j=active_nodes.succ[j]; j<N; j=active_nodes.succ[j]) {
          t_float const tmp = dist.ward(idx2,j);'''
rep2='''        n_nghbr[idx2] = j = active_nodes.succ[idx2]; // exists, maximally N-1
        ++gv_nn2;
        min = dist.ward(idx2,j);
        for (j=active_nodes.succ[j]; j<N; j=active_nodes.succ[j]) {
          ++gv_nn2;
          t_float const tmp = dist.ward(idx2,j);'''
assert pat2 in src
src=src.replace(pat2,rep2,1)
# invalidation loop
pat3='''      for (j=active_nodes.start; j<idx1; j=active_nodes.succ[j]) {
        if (n_nghbr[j] == idx2) {
          n_nghbr[j] = idx1; // invalidate
        }
      }'''
rep3='''      for (j=active_nodes.start; j<idx1; j=active_nodes.succ[j]) {
        ++gv_inval;
        if (n_nghbr[j] == idx2) {
          ++gv_inval_rows;
          n_nghbr[j] = idx1; // invalidate
        }
      }'''
assert pat3 in src
src=src.replace(pat3,rep3,1)
open('/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/instr_fastcluster.cpp','w').write(src)
print('patched')
