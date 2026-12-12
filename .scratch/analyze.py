import sys
W='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
sys.path.insert(0,W); import cmp2

def analyze(base_fn, new_fn, csvfn, dim, label):
    pts=cmp2.read_csv(csvfn,dim); cls=cmp2.canon_classes(pts); n=len(pts)
    ra=cmp2.read_rows(base_fn); rb=cmp2.read_rows(new_fn)
    ca=cmp2.cluster_sets(ra,n,cls); cb=cmp2.cluster_sets(rb,n,cls)
    # "coincidence merge" = a merge entirely within one duplicate class.
    # The reference can report tiny nonzero heights there; classify by set size 1.
    subst_diff=0; height_bad=0; size_bad=0; coincidence_rows=0; max_rel=0
    for t in range(n-1):
        sa,ha,za=ca[t]; sb,hb,zb=cb[t]
        single = (len(sa)==1 and len(sb)==1)
        if single and ha<=1e-9 and hb<=1e-9:
            coincidence_rows+=1; continue
        if sa!=sb: subst_diff+=1
        if abs(ha-hb)>1e-9*max(abs(ha),abs(hb),1e-300): height_bad+=1
        if za!=zb: size_bad+=1
        max_rel=max(max_rel, abs(ha-hb)/max(abs(ha),abs(hb),1e-300))
    print(f'{label}: rows={n-1} coincidence={coincidence_rows} substantive-partition-diff={subst_diff} height-diff={height_bad} size-diff={size_bad} max-rel-height={max_rel:.2e}')

analyze(W+'bd_b.txt',W+'bd_n.txt',W+'bigdup.csv',2,'bigdup-200k-2d')
analyze(W+'mb.txt',W+'mn.txt',W+'duppile.csv',2,'duppile-200k-2d')
