import sys
src=open('/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/src/fastcluster.cpp').read()
# Count update_leq in the Ward vector middle loop.
pat='''      // Update the distance matrix in the range (idx1, idx2).
      for ( ; j<idx2; j=active_nodes.succ[j]) {
        t_float const tmp = dist.ward(j, idx2);
        if (tmp < mindist[j]) {
          nn_distances.update_leq(j, tmp);
          n_nghbr[j] = idx2;
        }
        else if (n_nghbr[j]==idx2) {
          n_nghbr[j] = idx1; // invalidate
        }
      }'''
assert pat in src, 'pattern not found'
rep='''      // Update the distance matrix in the range (idx1, idx2).
      for ( ; j<idx2; j=active_nodes.succ[j]) {
        t_float const tmp = dist.ward(j, idx2);
        ++g_mid_rows;
        if (tmp < mindist[j]) {
          ++g_mid_updates;
          nn_distances.update_leq(j, tmp);
          n_nghbr[j] = idx2;
        }
        else if (n_nghbr[j]==idx2) {
          ++g_mid_inval;
          n_nghbr[j] = idx1; // invalidate
        }
      }'''
src=src.replace(pat,rep,1)
src=src.replace('template <method_codes_vector method, typename t_dissimilarity>\nstatic void generic_linkage_vector(const t_index N,',
 'static long long g_mid_rows=0,g_mid_updates=0,g_mid_inval=0;\ntemplate <method_codes_vector method, typename t_dissimilarity>\nstatic void generic_linkage_vector(const t_index N,',1)
open('/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/instr2_src.cpp','w').write(src)
print('ok')
