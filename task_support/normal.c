struct Pair { long x; double y; };
static long sum(int *p,int n) { long s=0; for(int i=0;i<n;i++)s+=p[i]; return s; }
static struct Pair change(struct Pair p) { p.x+=3; p.y+=0.5; return p; }
long task_normal(void) {
 int a[4]={2,4,6,8}; struct Pair p={19,1.5}; p=change(p);
 return sum(a,4)+p.x+(long)p.y;
}
