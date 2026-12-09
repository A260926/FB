#include<stdlib.h>
#include<stdio.h>
#include<math.h>
#include<string.h>
#include<assert.h>
#include"fdelmodc.h"

void vmess(char *fmt, ...);

/* Compact CFS-CPML storage.
 *
 * The convolution (memory) variables of a CPML are non-trivial only inside the
 * absorbing layer itself.  A derivative w.r.t. x needs its memory variable in
 * the left/right strips; a derivative w.r.t. z needs it in the top/bottom
 * strips.  Allocating full n2*n1 fields (the previous scheme used eight of them)
 * wasted ~98% of the memory.  Two strip types are used:
 *
 *   cpmlCoef : per-cell CFS coefficients (b,c,1/kappa), built once for a grid.
 *   cpmlPsi  : one convolution memory variable, several may share a cpmlCoef.
 *
 *   x strips (L/R): npml*n1 floats, index lx*n1 + iz
 *   z strips (T/B): n2*npml floats, index ix*npml + lz
 *
 * The CFS grading follows the LOCAL wave speed so that a high-velocity layer
 * entering the absorbing boundary is damped as strongly as a slow one.
 */
typedef struct {
	float *b, *c, *ik;
} cpmlCoefStrip;

typedef struct {
	float *L, *R, *T, *B;
} cpmlPsiStrip;

typedef struct {
	cpmlCoefStrip L, R, T, B;
	int   hasL, hasR, hasT, hasB;
	int   n1, n2;
	/* explicit geometry: base index and width (in cells) of each strip */
	int   xLbase, xLw, xRbase, xRw;
	int   zTbase, zTw, zBbase, zBw;
	/* inner-edge reference used in the normalised depth xi, and the
	 * half-cell offset (0 on face grids, 0.5 on cell-centre grids) */
	int   xLref, xRref, zTref, zBref;
	double off;
} cpmlCoef;

typedef struct {
	cpmlPsiStrip s;
	const cpmlCoef *cf;
} cpmlPsi;

/* ----- coefficient table allocation / release ----- */
static void cpml_coef_zero_strip(cpmlCoefStrip *s)
{
	free(s->b); s->b = NULL;
	free(s->c); s->c = NULL;
	free(s->ik); s->ik = NULL;
}

static void cpml_coef_free(cpmlCoef *m)
{
	cpml_coef_zero_strip(&m->L); cpml_coef_zero_strip(&m->R);
	cpml_coef_zero_strip(&m->T); cpml_coef_zero_strip(&m->B);
	memset(m, 0, sizeof(*m));
}

static void cpml_coef_strip_alloc(cpmlCoefStrip *s, size_t n)
{
	s->b  = (float *)calloc(n, sizeof(float)); assert(s->b);
	s->c  = (float *)calloc(n, sizeof(float)); assert(s->c);
	s->ik = (float *)calloc(n, sizeof(float)); assert(s->ik);
}

/* Geometry is supplied explicitly so a strip can be npml, npml+1 or npml-1 wide
 * to match the staggered-grid P/T masks exactly.  xLref..zBref are the
 * inner-edge reference indices used to grade xi; off is the half-cell offset
 * (0.5 for cell-centre grids, 0 for face grids). */
static void cpml_coef_init(cpmlCoef *m,
                           int hasL, int hasR, int hasT, int hasB,
                           int n1, int n2,
                           int xLbase, int xLw, int xRbase, int xRw,
                           int zTbase, int zTw, int zBbase, int zBw,
                           int xLref, int xRref, int zTref, int zBref,
                           double off)
{
	memset(m, 0, sizeof(*m));
	m->hasL = hasL; m->hasR = hasR; m->hasT = hasT; m->hasB = hasB;
	m->n1 = n1; m->n2 = n2;
	m->xLbase = xLbase; m->xLw = xLw; m->xRbase = xRbase; m->xRw = xRw;
	m->zTbase = zTbase; m->zTw = zTw; m->zBbase = zBbase; m->zBw = zBw;
	m->xLref = xLref; m->xRref = xRref; m->zTref = zTref; m->zBref = zBref;
	m->off = off;
	if (hasL) cpml_coef_strip_alloc(&m->L, (size_t)xLw*(size_t)n1);
	if (hasR) cpml_coef_strip_alloc(&m->R, (size_t)xRw*(size_t)n1);
	if (hasT) cpml_coef_strip_alloc(&m->T, (size_t)n2*(size_t)zTw);
	if (hasB) cpml_coef_strip_alloc(&m->B, (size_t)n2*(size_t)zBw);
}

/* ----- memory-variable allocation / release ----- */
static void cpml_psi_free(cpmlPsi *p)
{
	free(p->s.L); p->s.L = NULL;
	free(p->s.R); p->s.R = NULL;
	free(p->s.T); p->s.T = NULL;
	free(p->s.B); p->s.B = NULL;
	p->cf = NULL;
}

/* wantX/wantZ: this variable is used by x- and/or z-derivatives.
 * Strip sizes follow the coefficient geometry it is paired with. */
static void cpml_psi_alloc(cpmlPsi *p, const cpmlCoef *cf, int wantX, int wantZ)
{
	memset(p, 0, sizeof(*p));
	p->cf = cf;
	if (wantX) {
		if (cf->hasL) { p->s.L = (float *)calloc((size_t)cf->xLw*(size_t)cf->n1, sizeof(float)); assert(p->s.L); }
		if (cf->hasR) { p->s.R = (float *)calloc((size_t)cf->xRw*(size_t)cf->n1, sizeof(float)); assert(p->s.R); }
	}
	if (wantZ) {
		if (cf->hasT) { p->s.T = (float *)calloc((size_t)cf->n2*(size_t)cf->zTw, sizeof(float)); assert(p->s.T); }
		if (cf->hasB) { p->s.B = (float *)calloc((size_t)cf->n2*(size_t)cf->zBw, sizeof(float)); assert(p->s.B); }
	}
}

static void cpml_psi_zero(cpmlPsi *p)
{
	const cpmlCoef *m = p->cf;
	if (p->s.L) memset(p->s.L, 0, (size_t)m->xLw*(size_t)m->n1*sizeof(float));
	if (p->s.R) memset(p->s.R, 0, (size_t)m->xRw*(size_t)m->n1*sizeof(float));
	if (p->s.T) memset(p->s.T, 0, (size_t)m->n2*(size_t)m->zTw*sizeof(float));
	if (p->s.B) memset(p->s.B, 0, (size_t)m->n2*(size_t)m->zBw*sizeof(float));
}

/* Build the CFS coefficient tables.  sigmax uses cp_ref=cp_min for the
 * reflection-coefficient scaling, then each cell is rescaled by its local
 * speed, so sigma in a fast layer grows proportionally to that speed.
 * xi is the normalised depth into the layer (0 interface, 1 outer wall). */
static void cpml_profile(double xi, double cp, modPar mod, bndPar bnd,
                         double sigmax, float *out_b, float *out_c, float *out_ik)
{
	double mm = (bnd.m > 0.0) ? bnd.m : 2.0;
	double kmax = bnd.kmax, amax = bnd.amax;
	/* kappa and alpha grading exponents.  A kappa that turns on more gently
	 * (power > m) removes the spurious reflection from the abrupt onset of the
	 * real-coordinate stretch near grazing incidence; defaults keep the classic
	 * polynomial CPML when the optional parameters are not supplied. */
	double kpow = (bnd.kappa_pow > 0.0) ? bnd.kappa_pow : mm;
	double apow = (bnd.alpha_pow > 0.0) ? bnd.alpha_pow : 1.0;
	if (xi < 0.0) xi = 0.0;
	if (xi > 1.0) xi = 1.0;
	if (!(cp > 0.0)) cp = mod.cp_min;
	double sig = sigmax*cp*pow(xi, mm);
	double kap = 1.0 + (kmax-1.0)*pow(xi, kpow);
	double alp = amax*pow(1.0-xi, apow);
	double sak = sig + kap*alp;
	double b = exp(-(sig/kap + alp)*mod.dt);
	*out_b  = (float)b;
	*out_c  = (sak > 1e-30) ? (float)(sig/(kap*sak)*(b-1.0)) : 0.0f;
	*out_ik = (float)(1.0/kap);
}

static void cpml_coef_build(cpmlCoef *m, modPar mod, bndPar bnd,
                            const float *l2m, const float *roz)
{
	const double dx = mod.dx, L = m->xLw*mod.dx;
	double mm = (bnd.m > 0.0) ? bnd.m : 2.0;
	double Rr = (bnd.R > 0.0) ? bnd.R : 1e-5;
	double sigmax = (mm+1.0)/(2.0*L)*log(1.0/Rr);
	int ix, iz, l;
	size_t k;
	const double off = m->off;

	/* local P speed from staggered coefficients:
	 * l2m=(dt/dx)cp^2 ro, roz=(dt/dx)/ro => cp=sqrt(l2m*roz)*dx/dt */
	#define CPML_CP(idx) ( (l2m && roz) ? \
		(sqrt(fmax((double)l2m[idx]*(double)roz[idx],0.0))*dx/mod.dt) : (double)mod.cp_min )

	/* A material interface crossing a side PML produces an abrupt jump in sigma
	 * and hence a spurious reflection.  Smooth the local speed vertically inside
	 * each x-strip over a few cells so the damping grades continuously across
	 * the interface (the wave-propagation arrays themselves are untouched). */
	if (m->L.b || m->R.b) {
		int nstrip = m->L.b ? m->xLw : m->xRw;
		float *sm = (float *)malloc((size_t)nstrip*(size_t)m->n1*sizeof(float));
		assert(sm);
		for (l=0; l<nstrip; l++) {
			int bxx = m->L.b ? (m->xLbase+l) : (m->xRbase+l);
			for (iz=0; iz<m->n1; iz++) sm[l*m->n1+iz] = (float)CPML_CP(bxx*m->n1+iz);
		}
		for (l=0; l<nstrip; l++) {
			float prev = sm[l*m->n1+0];
			for (iz=1; iz<m->n1-1; iz++) {
				size_t kk = (size_t)l*m->n1+iz;
				float v = 0.25f*prev + 0.5f*sm[kk] + 0.25f*sm[kk+1];
				prev = sm[kk]; sm[kk] = v;
			}
		}
		if (m->L.b) {
			for (l=0; l<m->xLw; l++) {
				ix = m->xLbase + l;
				double xi = ((double)m->xLref - ix - off)/(double)m->xLw;
				for (iz=0; iz<m->n1; iz++) {
					k = (size_t)l*m->n1 + iz;
					cpml_profile(xi, sm[k], mod, bnd, sigmax,
					             &m->L.b[k], &m->L.c[k], &m->L.ik[k]);
				}
			}
		}
		if (m->R.b) {
			for (l=0; l<m->xRw; l++) {
				ix = m->xRbase + l;
				double xi = ((double)(ix - m->xRref) + 1.0 - off)/(double)m->xRw;
				int sl = l; /* same width ordering */
				for (iz=0; iz<m->n1; iz++) {
					k = (size_t)l*m->n1 + iz;
					cpml_profile(xi, sm[(size_t)sl*m->n1+iz], mod, bnd, sigmax,
					             &m->R.b[k], &m->R.c[k], &m->R.ik[k]);
				}
			}
		}
		free(sm);
	}
	if (m->T.b) {
		for (ix=0; ix<m->n2; ix++) {
			for (l=0; l<m->zTw; l++) {
				iz = m->zTbase + l;
				double xi = ((double)m->zTref - iz - off)/(double)m->zTw;
				k = (size_t)ix*m->zTw + l;
				cpml_profile(xi, CPML_CP(ix*m->n1+iz), mod, bnd, sigmax,
				             &m->T.b[k], &m->T.c[k], &m->T.ik[k]);
			}
		}
	}
	if (m->B.b) {
		for (ix=0; ix<m->n2; ix++) {
			for (l=0; l<m->zBw; l++) {
				iz = m->zBbase + l;
				double xi = ((double)(iz - m->zBref) + 1.0 - off)/(double)m->zBw;
				k = (size_t)ix*m->zBw + l;
				cpml_profile(xi, CPML_CP(ix*m->n1+iz), mod, bnd, sigmax,
				             &m->B.b[k], &m->B.c[k], &m->B.ik[k]);
			}
		}
	}
	#undef CPML_CP
}

int boundariesP(modPar mod, bndPar bnd, float *vx, float *vz, float *tzz, float *txx, float *txz, float *rox, float *roz, float *l2m, float *lam, float *mul, int itime, int verbose)
{
/*********************************************************************

   AUTHOR:
		   Jan Thorbecke (janth@xs4all.nl)
		   The Netherlands 

***********************************************************************/

	float c1, c2;
	float dvx, dvz;
	int   ix, iz, ibnd, ib, ibx, ibz;
	int   nx, nz, n1, n2;
	int   ixo, ixe, izo, ize;
    int   npml, pml, zmin, zmax, kz;
    int   has_lef_pml, has_rig_pml, has_top_pml, has_bot_pml;
    float dpx, dpz, *p;
    /* Compact strip-based CPML state (allocated only while PML is active).
     * cf  : per-cell CFS coefficients on the velocity-face grid
     * px  : convolution variable for the x-derivative (vx equation)
     * pz  : convolution variable for the z-derivative (vz equation)
     * The elastic scheme needs one variable per component/derivative. */
    static cpmlCoef cf;
    static cpmlPsi psi_xx, psi_xz, psi_zz, psi_zx;
    static int allocated=0;
    /* 4th-order staggered stencil; for acoustics use the same L2-optimised
     * coefficients as the interior acoustic4 kernel so the CPML correction
     * cancels the interior derivative exactly at the layer interface. */
    if (mod.ischeme == 1) {
        c1 = 1.129042f;
        c2 = -0.04301412f;
    }
    else {
        c1 = 9.0/8.0;
        c2 = -1.0/24.0;
    }
	nx  = mod.nx;
    nz  = mod.nz;
    n1  = mod.naz;
    n2  = mod.nax;
    has_lef_pml = (bnd.lef==2);
    has_rig_pml = (bnd.rig==2);
    has_top_pml = (bnd.top==2);
    has_bot_pml = (bnd.bot==2);
    pml = (has_top_pml || has_bot_pml || has_lef_pml || has_rig_pml);

	ibnd = mod.iorder/2-1;

	if (mod.ischeme <= 2) { /* Acoustic scheme */
		if (bnd.top==1 || bnd.top==5 ) { /* free(1) moving(5) surface at top */
#pragma omp	for private (ix, iz) nowait
			for (ix=mod.ioPx; ix<mod.iePx; ix++) {
				iz = bnd.surface[ix];
				//fprintf(stderr,"free ix=%d iz=%d\n", ix, iz);
				vz[ix*n1+iz]   = vz[ix*n1+iz+1];
				vz[ix*n1+iz-1] = vz[ix*n1+iz+2];
			}
		}
	}
/************************************************************/
/* rigid boundary condition clears velocities on boundaries */
/************************************************************/

	if (bnd.top==3) { /* rigid surface at top */
#pragma omp for private (ix, iz) nowait
#pragma simd
		for (ix=1; ix<=nx; ix++) {
			//vx[ix*n1+ibnd] = 0.0;
			vz[ix*n1+ibnd] = -vz[ix*n1+ibnd+1];
            for (ib=1; ib<=ibnd; ib++) { 
                vz[ix*n1+ibnd-ib] = -vz[ix*n1+ibnd+1+ib];
            }
            /*
			if (mod.iorder >= 4) vz[ix*n1+ibnd-1] = -vz[ix*n1+ibnd+2];
			if (mod.iorder >= 6) vz[ix*n1+ibnd-2] = -vz[ix*n1+ibnd+3];
            */
		}
	}
	if (bnd.rig==3) { /* rigid surface at right */
#pragma omp for private (ix, iz) nowait
#pragma simd
		for (iz=1; iz<=nz; iz++) {
			//vz[(nx+ibnd-1)*n1+iz] = 0.0;
			vx[(nx+ibnd)*n1+iz]   = -vx[(nx+ibnd-1)*n1+iz];
            for (ib=1; ib<=ibnd; ib++) { 
                vx[(nx+ibnd+ib)*n1+iz] = -vx[(nx-ib)*n1+iz];
            }
			/*if (mod.iorder == 4) vx[(nx+2)*n1+iz] = -vx[(nx-1)*n1+iz];
			if (mod.iorder == 6) {
				vx[(nx+1)*n1+iz] = -vx[(nx)*n1+iz];
				vx[(nx+3)*n1+iz] = -vx[(nx-2)*n1+iz];
			}*/
		}
	}
	if (bnd.bot==3) { /* rigid surface at bottom */
#pragma omp for private (ix, iz) nowait
#pragma simd
		for (ix=1; ix<=nx; ix++) {
			//vx[ix*n1+nz+ibnd-1] = 0.0;
			vz[ix*n1+nz+ibnd]   = -vz[ix*n1+nz+ibnd-1];
            for (ib=1; ib<=ibnd; ib++) { 
                vz[ix*n1+nz+ibnd+ib] = -vz[ix*n1+nz-ib];
            }
			/*if (mod.iorder == 4) vz[ix*n1+nz+2] = -vz[ix*n1+nz-1];
			if (mod.iorder == 6) {
				vz[ix*n1+nz+1] = -vz[ix*n1+nz];
				vz[ix*n1+nz+3] = -vz[ix*n1+nz-2];
			}*/
		}
	}
	if (bnd.lef==3) { /* rigid surface at left */
#pragma omp for private (ix, iz) nowait
#pragma simd
		for (iz=1; iz<=nz; iz++) {
			//vz[ibnd*n1+iz] = 0.0;
			vx[ibnd*n1+iz] = -vx[(ibnd+1)*n1+iz];
            for (ib=1; ib<=ibnd; ib++) { 
                vx[(ib-ibnd)*n1+iz] = -vx[(ibnd+1+ib)*n1+iz];
            }
			/*if (mod.iorder == 4) vx[0*n1+iz] = -vx[3*n1+iz];
			if (mod.iorder == 6) {
				vx[1*n1+iz] = -vx[4*n1+iz];
				vx[0*n1+iz] = -vx[5*n1+iz];
			}*/
		}
	}

    

/************************************************************/
/* PML boundaries : only for acoustic 4th order scheme	  */
/************************************************************/

    npml=bnd.npml; /* length of pml in grid-points */
    if ( (npml != 0) && (allocated==0) && pml) {
#pragma omp master
{
        /* Release any state from a previous shot before re-allocating. */
        cpml_coef_free(&cf);
        cpml_psi_free(&psi_xx); cpml_psi_free(&psi_xz);
        cpml_psi_free(&psi_zz); cpml_psi_free(&psi_zx);

        /* Coefficient geometry = velocity-face grid: all strips are npml wide.
         * x strips line up with the vx rows, z strips with the vz columns. */
        cpml_coef_init(&cf, has_lef_pml, has_rig_pml, has_top_pml, has_bot_pml,
                       n1, n2,
                       mod.ioXx-npml, npml, mod.ieXx, npml,
                       mod.ioZz-npml, npml, mod.ieZz, npml,
                       mod.ioXx, mod.ieXx, mod.ioZz, mod.ieZz, 0.0);
        cpml_coef_build(&cf, mod, bnd, l2m, roz);

        if (mod.ischeme == 1) { /* acoustic: one variable per derivative */
            cpml_psi_alloc(&psi_xx, &cf, 1, 0); /* d/dx memory variable (vx) */
            cpml_psi_alloc(&psi_zz, &cf, 0, 1); /* d/dz memory variable (vz) */
        }
        else { /* elastic: vx and vz each carry two derivatives */
            cpml_psi_alloc(&psi_xx, &cf, 1, 0); /* vx, d/dx */
            cpml_psi_alloc(&psi_xz, &cf, 0, 1); /* vx, d/dz */
            cpml_psi_alloc(&psi_zz, &cf, 1, 0); /* vz, d/dx */
            cpml_psi_alloc(&psi_zx, &cf, 0, 1); /* vz, d/dz */
        }
        allocated = 1;
        if (verbose>=4) vmess("CFS-CPML boundP: compact strips npml=%d n1=%d n2=%d", npml, n1, n2);
}
#pragma omp barrier
    }

	if (mod.ischeme == 1 && pml) { /* Acoustic CFS-CPML */
        p = tzz;

        if (itime == 0) {
#pragma omp master
{
            cpml_psi_zero(&psi_xx);
            cpml_psi_zero(&psi_zz);
}
#pragma omp barrier
        }

        /* vx update (uses dp/dx only).
         * L/R strips get the CPML-corrected derivative; the top/bottom strip
         * cells at interior x are skipped by the main kernel and need the plain
         * derivative (their x-direction is interior, hence no x memory var). */
        zmin = ((mod.ioXz-npml)>0?(mod.ioXz-npml):0);
        zmax = ((mod.ieXz+npml)<n1?(mod.ieXz+npml):n1);

        if (has_lef_pml) {
#pragma omp for private(ix, iz, dpx) schedule(static)
            for (ix=mod.ioXx-npml; ix<mod.ioXx; ix++) {
                const int lx = ix-(mod.ioXx-npml);
                const float *bb=cf.L.b, *cc=cf.L.c, *kk=cf.L.ik;
                float *ps = psi_xx.s.L;
#pragma omp simd
                for (iz=zmin; iz<zmax; iz++) {
                    int i = ix*n1+iz;
                    int k = lx*n1+iz;
                    dpx = c1*(p[i]    - p[i-n1]) +
                          c2*(p[i+n1] - p[i-2*n1]);
                    ps[k] = bb[k]*ps[k] + cc[k]*dpx;
                    dpx = kk[k]*dpx + ps[k];
                    vx[i] -= rox[i]*dpx;
                }
            }
        }
        if (has_rig_pml) {
#pragma omp for private(ix, iz, dpx) schedule(static)
            for (ix=mod.ieXx; ix<mod.ieXx+npml; ix++) {
                const int lx = ix-mod.ieXx;
                const float *bb=cf.R.b, *cc=cf.R.c, *kk=cf.R.ik;
                float *ps = psi_xx.s.R;
#pragma omp simd
                for (iz=zmin; iz<zmax; iz++) {
                    int i = ix*n1+iz;
                    int k = lx*n1+iz;
                    dpx = c1*(p[i]    - p[i-n1]) +
                          c2*(p[i+n1] - p[i-2*n1]);
                    ps[k] = bb[k]*ps[k] + cc[k]*dpx;
                    dpx = kk[k]*dpx + ps[k];
                    vx[i] -= rox[i]*dpx;
                }
            }
        }
        if (has_top_pml) {
#pragma omp for private(ix, iz, dpx) schedule(static)
            for (ix=mod.ioXx; ix<mod.ieXx; ix++) {
#pragma omp simd
                for (iz=mod.ioXz-npml; iz<mod.ioXz; iz++) {
                    int i = ix*n1+iz;
                    dpx = c1*(p[i]    - p[i-n1]) +
                          c2*(p[i+n1] - p[i-2*n1]);
                    vx[i] -= rox[i]*dpx; /* interior x direction: plain derivative */
                }
            }
        }
        if (has_bot_pml) {
#pragma omp for private(ix, iz, dpx) schedule(static)
            for (ix=mod.ioXx; ix<mod.ieXx; ix++) {
#pragma omp simd
                for (iz=mod.ieXz; iz<mod.ieXz+npml; iz++) {
                    int i = ix*n1+iz;
                    dpx = c1*(p[i]    - p[i-n1]) +
                          c2*(p[i+n1] - p[i-2*n1]);
                    vx[i] -= rox[i]*dpx; /* interior x direction: plain derivative */
                }
            }
        }

        /* vz update (uses dp/dz only).  The x-strip columns are interior in z,
         * except where they cross the top/bottom PML (the corners); there the
         * z-convolution from psi_zz's T/B strips is applied. */
        zmin = ((mod.ioZz-npml)>0?(mod.ioZz-npml):0);
        zmax = ((mod.ieZz+npml)<n1?(mod.ieZz+npml):n1);
        if (has_lef_pml) {
#pragma omp for private(ix, iz, dpz, kz) schedule(static)
            for (ix=mod.ioZx-npml; ix<mod.ioZx; ix++) {
                for (iz=zmin; iz<zmax; iz++) {
                    int i = ix*n1+iz;
                    dpz = c1*(p[i]   - p[i-1]) +
                          c2*(p[i+1] - p[i-2]);
                    if (has_top_pml && iz < mod.ioZz) {
                        kz = ix*npml + (iz-(mod.ioZz-npml));
                        float *ps = psi_zz.s.T;
                        ps[kz] = cf.T.b[kz]*ps[kz] + cf.T.c[kz]*dpz;
                        dpz = cf.T.ik[kz]*dpz + ps[kz];
                    }
                    else if (has_bot_pml && iz >= mod.ieZz) {
                        kz = ix*npml + (iz-mod.ieZz);
                        float *ps = psi_zz.s.B;
                        ps[kz] = cf.B.b[kz]*ps[kz] + cf.B.c[kz]*dpz;
                        dpz = cf.B.ik[kz]*dpz + ps[kz];
                    }
                    vz[i] -= roz[i]*dpz;
                }
            }
        }
        if (has_rig_pml) {
#pragma omp for private(ix, iz, dpz, kz) schedule(static)
            for (ix=mod.ieZx; ix<mod.ieZx+npml; ix++) {
                for (iz=zmin; iz<zmax; iz++) {
                    int i = ix*n1+iz;
                    dpz = c1*(p[i]   - p[i-1]) +
                          c2*(p[i+1] - p[i-2]);
                    if (has_top_pml && iz < mod.ioZz) {
                        kz = ix*npml + (iz-(mod.ioZz-npml));
                        float *ps = psi_zz.s.T;
                        ps[kz] = cf.T.b[kz]*ps[kz] + cf.T.c[kz]*dpz;
                        dpz = cf.T.ik[kz]*dpz + ps[kz];
                    }
                    else if (has_bot_pml && iz >= mod.ieZz) {
                        kz = ix*npml + (iz-mod.ieZz);
                        float *ps = psi_zz.s.B;
                        ps[kz] = cf.B.b[kz]*ps[kz] + cf.B.c[kz]*dpz;
                        dpz = cf.B.ik[kz]*dpz + ps[kz];
                    }
                    vz[i] -= roz[i]*dpz;
                }
            }
        }
        if (has_top_pml) {
#pragma omp for private(ix, iz, dpz) schedule(static)
            for (ix=mod.ioZx; ix<mod.ieZx; ix++) {
                const float *bb=cf.T.b, *cc=cf.T.c, *kk=cf.T.ik;
                float *ps = psi_zz.s.T;
#pragma omp simd
                for (iz=mod.ioZz-npml; iz<mod.ioZz; iz++) {
                    int i = ix*n1+iz;
                    int k = ix*npml + (iz-(mod.ioZz-npml));
                    dpz = c1*(p[i]   - p[i-1]) +
                          c2*(p[i+1] - p[i-2]);
                    ps[k] = bb[k]*ps[k] + cc[k]*dpz;
                    dpz = kk[k]*dpz + ps[k];
                    vz[i] -= roz[i]*dpz;
                }
            }
        }
        if (has_bot_pml) {
#pragma omp for private(ix, iz, dpz) schedule(static)
            for (ix=mod.ioZx; ix<mod.ieZx; ix++) {
                const float *bb=cf.B.b, *cc=cf.B.c, *kk=cf.B.ik;
                float *ps = psi_zz.s.B;
#pragma omp simd
                for (iz=mod.ieZz; iz<mod.ieZz+npml; iz++) {
                    int i = ix*n1+iz;
                    int k = ix*npml + (iz-mod.ieZz);
                    dpz = c1*(p[i]   - p[i-1]) +
                          c2*(p[i+1] - p[i-2]);
                    ps[k] = bb[k]*ps[k] + cc[k]*dpz;
                    dpz = kk[k]*dpz + ps[k];
                    vz[i] -= roz[i]*dpz;
                }
            }
        }

        /* Fill ghost cells before pressure update.
         * Keep 4th-order pressure stencils symmetric on both low/high-index faces. */
        if (bnd.lef == 2) {
#pragma omp for private(iz)
            for (iz=0; iz<n1; iz++) {
                vx[1*n1+iz] = vx[2*n1+iz];
                vx[0*n1+iz] = vx[2*n1+iz];
                vz[1*n1+iz] = vz[2*n1+iz];
                vz[0*n1+iz] = vz[2*n1+iz];
            }
        }
        if (bnd.top == 2) {
#pragma omp for private(ix)
            for (ix=0; ix<n2; ix++) {
                vx[ix*n1+1] = vx[ix*n1+2];
                vx[ix*n1+0] = vx[ix*n1+2];
                vz[ix*n1+1] = vz[ix*n1+2];
                vz[ix*n1+0] = vz[ix*n1+2];
            }
        }

	} /* end acoustic CFS-CPML */

    if (mod.ischeme == 3 && pml) { /* Elastic CFS-CPML: full velocity update in PML */
        if (itime == 0) {
#pragma omp master
{
            cpml_psi_zero(&psi_xx); cpml_psi_zero(&psi_xz);
            cpml_psi_zero(&psi_zz); cpml_psi_zero(&psi_zx);
}
#pragma omp barrier
        }

        /* vx: update all PML cells skipped by elastic4 main kernel.
         * d/dx uses the x-strips (psi_xx); d/dz uses the z-strips (psi_xz),
         * which also cover the corner columns inside the x-PML. */
        zmin = ((mod.ioXz-npml)>0?(mod.ioXz-npml):0);
        zmax = ((mod.ieXz+npml)<n1?(mod.ieXz+npml):n1);

       if (has_lef_pml) {
#pragma omp for private(ix, iz, dpx, dpz) schedule(static)
            for (ix=mod.ioXx-npml; ix<mod.ioXx; ix++) {
                const int lx = ix-(mod.ioXx-npml);
                const float *bx=cf.L.b, *cx=cf.L.c, *kx=cf.L.ik;
                float *psx = psi_xx.s.L;
                for (iz=zmin; iz<zmax; iz++) {
                    int i = ix*n1+iz, k, kz;
                    dpx = c1*(txx[i]     - txx[i-n1]) +
                          c2*(txx[i+n1]  - txx[i-2*n1]);
                    k = lx*n1+iz;
                    psx[k] = bx[k]*psx[k] + cx[k]*dpx;
                    dpx = kx[k]*dpx + psx[k];

                    dpz = c1*(txz[i+1] - txz[i]) +
                          c2*(txz[i+2] - txz[i-1]);
                    if (has_top_pml && iz < mod.ioZz) {
                        kz = ix*npml + (iz-(mod.ioZz-npml));
                        float *ps = psi_xz.s.T;
                        ps[kz] = cf.T.b[kz]*ps[kz] + cf.T.c[kz]*dpz;
                        dpz = cf.T.ik[kz]*dpz + ps[kz];
                    }
                    else if (has_bot_pml && iz >= mod.ieZz) {
                        kz = ix*npml + (iz-mod.ieZz);
                        float *ps = psi_xz.s.B;
                        ps[kz] = cf.B.b[kz]*ps[kz] + cf.B.c[kz]*dpz;
                        dpz = cf.B.ik[kz]*dpz + ps[kz];
                    }
                    vx[i] -= rox[i]*(dpx + dpz);
                }
            }
       }
       if (has_rig_pml) {
#pragma omp for private(ix, iz, dpx, dpz) schedule(static)
            for (ix=mod.ieXx; ix<mod.ieXx+npml; ix++) {
                const int lx = ix-mod.ieXx;
                const float *bx=cf.R.b, *cx=cf.R.c, *kx=cf.R.ik;
                float *psx = psi_xx.s.R;
                for (iz=zmin; iz<zmax; iz++) {
                    int i = ix*n1+iz, k, kz;
                    dpx = c1*(txx[i]     - txx[i-n1]) +
                          c2*(txx[i+n1]  - txx[i-2*n1]);
                    k = lx*n1+iz;
                    psx[k] = bx[k]*psx[k] + cx[k]*dpx;
                    dpx = kx[k]*dpx + psx[k];

                    dpz = c1*(txz[i+1] - txz[i]) +
                          c2*(txz[i+2] - txz[i-1]);
                    if (has_top_pml && iz < mod.ioZz) {
                        kz = ix*npml + (iz-(mod.ioZz-npml));
                        float *ps = psi_xz.s.T;
                        ps[kz] = cf.T.b[kz]*ps[kz] + cf.T.c[kz]*dpz;
                        dpz = cf.T.ik[kz]*dpz + ps[kz];
                    }
                    else if (has_bot_pml && iz >= mod.ieZz) {
                        kz = ix*npml + (iz-mod.ieZz);
                        float *ps = psi_xz.s.B;
                        ps[kz] = cf.B.b[kz]*ps[kz] + cf.B.c[kz]*dpz;
                        dpz = cf.B.ik[kz]*dpz + ps[kz];
                    }
                    vx[i] -= rox[i]*(dpx + dpz);
                }
            }
       }
       if (has_top_pml) {
#pragma omp for private(ix, iz, dpx, dpz) schedule(static)
            for (ix=mod.ioXx; ix<mod.ieXx; ix++) {
                const float *bt=cf.T.b, *ct=cf.T.c, *kt=cf.T.ik;
                float *psz = psi_xz.s.T;
                for (iz=mod.ioXz-npml; iz<mod.ioXz; iz++) {
                    int i = ix*n1+iz, kz;
                    dpx = c1*(txx[i]     - txx[i-n1]) +
                          c2*(txx[i+n1]  - txx[i-2*n1]); /* interior x: plain */
                    dpz = c1*(txz[i+1]   - txz[i]) +
                          c2*(txz[i+2]   - txz[i-1]);
                    kz = ix*npml + (iz-(mod.ioZz-npml));
                    psz[kz] = bt[kz]*psz[kz] + ct[kz]*dpz;
                    dpz = kt[kz]*dpz + psz[kz];
                    vx[i] -= rox[i]*(dpx + dpz);
                }
            }
       }
       if (has_bot_pml) {
#pragma omp for private(ix, iz, dpx, dpz) schedule(static)
            for (ix=mod.ioXx; ix<mod.ieXx; ix++) {
                const float *bb=cf.B.b, *cb=cf.B.c, *kb=cf.B.ik;
                float *psz = psi_xz.s.B;
                for (iz=mod.ieXz; iz<mod.ieXz+npml; iz++) {
                    int i = ix*n1+iz, kz;
                    dpx = c1*(txx[i]     - txx[i-n1]) +
                          c2*(txx[i+n1]  - txx[i-2*n1]); /* interior x: plain */
                    dpz = c1*(txz[i+1]   - txz[i]) +
                          c2*(txz[i+2]   - txz[i-1]);
                    kz = ix*npml + (iz-mod.ieZz);
                    psz[kz] = bb[kz]*psz[kz] + cb[kz]*dpz;
                    dpz = kb[kz]*dpz + psz[kz];
                    vx[i] -= rox[i]*(dpx + dpz);
                }
            }
       }

        /* vz: update all PML cells skipped by elastic4 main kernel.
         * d/dz uses the z-strips (psi_zx); d/dx uses the x-strips (psi_zz). */
        zmin = ((mod.ioZz-npml)>0?(mod.ioZz-npml):0);
        zmax = ((mod.ieZz+npml)<n1?(mod.ieZz+npml):n1);
        if (has_lef_pml) {
#pragma omp for private(ix, iz, dpx, dpz) schedule(static)
            for (ix=mod.ioZx-npml; ix<mod.ioZx; ix++) {
                const int lx = ix-(mod.ioZx-npml);
                const float *bx=cf.L.b, *cx=cf.L.c, *kx=cf.L.ik;
                float *psx = psi_zz.s.L;
                for (iz=zmin; iz<zmax; iz++) {
                    int i = ix*n1+iz, k, kz;
                    dpz = c1*(tzz[i]   - tzz[i-1]) +
                          c2*(tzz[i+1] - tzz[i-2]);
                    if (has_top_pml && iz < mod.ioZz) {
                        kz = ix*npml + (iz-(mod.ioZz-npml));
                        float *ps = psi_zx.s.T;
                        ps[kz] = cf.T.b[kz]*ps[kz] + cf.T.c[kz]*dpz;
                        dpz = cf.T.ik[kz]*dpz + ps[kz];
                    }
                    else if (has_bot_pml && iz >= mod.ieZz) {
                        kz = ix*npml + (iz-mod.ieZz);
                        float *ps = psi_zx.s.B;
                        ps[kz] = cf.B.b[kz]*ps[kz] + cf.B.c[kz]*dpz;
                        dpz = cf.B.ik[kz]*dpz + ps[kz];
                    }

                    dpx = c1*(txz[i+n1]   - txz[i]) +
                          c2*(txz[i+2*n1] - txz[i-n1]);
                    k = lx*n1+iz;
                    psx[k] = bx[k]*psx[k] + cx[k]*dpx;
                    dpx = kx[k]*dpx + psx[k];
                    vz[i] -= roz[i]*(dpz + dpx);
                }
            }
        }
        if (has_rig_pml) {
#pragma omp for private(ix, iz, dpx, dpz) schedule(static)
            for (ix=mod.ieZx; ix<mod.ieZx+npml; ix++) {
                const int lx = ix-mod.ieZx;
                const float *bx=cf.R.b, *cx=cf.R.c, *kx=cf.R.ik;
                float *psx = psi_zz.s.R;
                for (iz=zmin; iz<zmax; iz++) {
                    int i = ix*n1+iz, k, kz;
                    dpz = c1*(tzz[i]   - tzz[i-1]) +
                          c2*(tzz[i+1] - tzz[i-2]);
                    if (has_top_pml && iz < mod.ioZz) {
                        kz = ix*npml + (iz-(mod.ioZz-npml));
                        float *ps = psi_zx.s.T;
                        ps[kz] = cf.T.b[kz]*ps[kz] + cf.T.c[kz]*dpz;
                        dpz = cf.T.ik[kz]*dpz + ps[kz];
                    }
                    else if (has_bot_pml && iz >= mod.ieZz) {
                        kz = ix*npml + (iz-mod.ieZz);
                        float *ps = psi_zx.s.B;
                        ps[kz] = cf.B.b[kz]*ps[kz] + cf.B.c[kz]*dpz;
                        dpz = cf.B.ik[kz]*dpz + ps[kz];
                    }

                    dpx = c1*(txz[i+n1]   - txz[i]) +
                          c2*(txz[i+2*n1] - txz[i-n1]);
                    k = lx*n1+iz;
                    psx[k] = bx[k]*psx[k] + cx[k]*dpx;
                    dpx = kx[k]*dpx + psx[k];
                    vz[i] -= roz[i]*(dpz + dpx);
                }
            }
        }
        if (has_top_pml) {
#pragma omp for private(ix, iz, dpx, dpz) schedule(static)
            for (ix=mod.ioZx; ix<mod.ieZx; ix++) {
                const float *bt=cf.T.b, *ct=cf.T.c, *kt=cf.T.ik;
                float *psz = psi_zx.s.T;
                for (iz=mod.ioZz-npml; iz<mod.ioZz; iz++) {
                    int i = ix*n1+iz, kz;
                    dpz = c1*(tzz[i]   - tzz[i-1]) +
                          c2*(tzz[i+1] - tzz[i-2]);
                    kz = ix*npml + (iz-(mod.ioZz-npml));
                    psz[kz] = bt[kz]*psz[kz] + ct[kz]*dpz;
                    dpz = kt[kz]*dpz + psz[kz];

                    dpx = c1*(txz[i+n1]   - txz[i]) +
                          c2*(txz[i+2*n1] - txz[i-n1]); /* interior x: plain */
                    vz[i] -= roz[i]*(dpz + dpx);
                }
            }
        }
        if (has_bot_pml) {
#pragma omp for private(ix, iz, dpx, dpz) schedule(static)
            for (ix=mod.ioZx; ix<mod.ieZx; ix++) {
                const float *bb=cf.B.b, *cb=cf.B.c, *kb=cf.B.ik;
                float *psz = psi_zx.s.B;
                for (iz=mod.ieZz; iz<mod.ieZz+npml; iz++) {
                    int i = ix*n1+iz, kz;
                    dpz = c1*(tzz[i]   - tzz[i-1]) +
                          c2*(tzz[i+1] - tzz[i-2]);
                    kz = ix*npml + (iz-mod.ieZz);
                    psz[kz] = bb[kz]*psz[kz] + cb[kz]*dpz;
                    dpz = kb[kz]*dpz + psz[kz];

                    dpx = c1*(txz[i+n1]   - txz[i]) +
                          c2*(txz[i+2*n1] - txz[i-n1]); /* interior x: plain */
                    vz[i] -= roz[i]*(dpz + dpx);
                }
            }
        }

        /* Fill outer ghost cells with linear extrapolation so 4th-order stress
         * stencils in boundariesV have symmetric closure at all four sides. */
        if (bnd.lef == 2) {
#pragma omp for private(iz)
            for (iz=0; iz<n1; iz++) {
                vx[1*n1+iz] = vx[2*n1+iz];
                vx[0*n1+iz] = vx[2*n1+iz];
                vz[1*n1+iz] = vz[2*n1+iz];
                vz[0*n1+iz] = vz[2*n1+iz];
            }
        }
        if (bnd.top == 2) {
#pragma omp for private(ix)
            for (ix=0; ix<n2; ix++) {
                vx[ix*n1+1] = vx[ix*n1+2];
                vx[ix*n1+0] = vx[ix*n1+2];
                vz[ix*n1+1] = vz[ix*n1+2];
                vz[ix*n1+0] = vz[ix*n1+2];
            }
        }
    } /* end elastic CFS-CPML */
  
    
    
    
/************************************************************/
/* Tapered boundaries for both elastic and acoustic schemes */
/* compute all field values in tapered areas				*/
/************************************************************/

	/*********/
	/*  Top  */
	/*********/
	if (bnd.top==4) {
		
		if (mod.ischeme <= 2) { /* Acoustic scheme */
			
			/* Vx field */
			ixo = mod.ioXx;
			ixe = mod.ieXx;
			izo = mod.ioXz-bnd.npml;
			ize = mod.ioXz;
	
			ib = (bnd.npml+izo-1);
#pragma omp for private(ix,iz)
			for (ix=ixo; ix<ixe; ix++) {
#pragma simd
				for (iz=izo; iz<ize; iz++) {
					vx[ix*n1+iz] -= rox[ix*n1+iz]*(
									c1*(tzz[ix*n1+iz]	 - tzz[(ix-1)*n1+iz]) +
									c2*(tzz[(ix+1)*n1+iz] - tzz[(ix-2)*n1+iz]));

					vx[ix*n1+iz]   *= bnd.tapx[ib-iz];
				}
			}
			/* right top corner */
			if (bnd.rig==4) {
				ixo = mod.ieXx;
				ixe = ixo+bnd.npml;
				ibz = (bnd.npml+izo-1);
				ibx = (ixo);
#pragma omp for private(ix,iz)
				for (ix=ixo; ix<ixe; ix++) {
#pragma simd
					for (iz=izo; iz<ize; iz++) {
						vx[ix*n1+iz] -= rox[ix*n1+iz]*(
									c1*(tzz[ix*n1+iz]	 - tzz[(ix-1)*n1+iz]) +
									c2*(tzz[(ix+1)*n1+iz] - tzz[(ix-2)*n1+iz]));
	
						vx[ix*n1+iz]   *= bnd.tapxz[(ix-ibx)*bnd.npml+(ibz-iz)];
					}
				}
			}
			/* left top corner */
			if (bnd.lef==4) {
				ixo = mod.ioXx-bnd.npml;
				ixe = mod.ioXx;
				ibz = (bnd.npml+izo-1);
				ibx = (bnd.npml+ixo-1);
#pragma omp for private(ix,iz)
				for (ix=ixo; ix<ixe; ix++) {
#pragma simd
					for (iz=izo; iz<ize; iz++) {
						vx[ix*n1+iz] -= rox[ix*n1+iz]*(
									c1*(tzz[ix*n1+iz]	 - tzz[(ix-1)*n1+iz]) +
									c2*(tzz[(ix+1)*n1+iz] - tzz[(ix-2)*n1+iz]));
						
						vx[ix*n1+iz]   *= bnd.tapxz[(ibx-ix)*bnd.npml+(ibz-iz)];
					}
				}
			}

			
			/* Vz field */
			ixo = mod.ioZx;
			ixe = mod.ieZx;
			izo = mod.ioZz-bnd.npml;
			ize = mod.ioZz;
	
			ib = (bnd.npml+izo-1);
#pragma omp for private (ix, iz) 
			for (ix=ixo; ix<ixe; ix++) {
#pragma simd
				for (iz=izo; iz<ize; iz++) {
					vz[ix*n1+iz] -= roz[ix*n1+iz]*(
								c1*(tzz[ix*n1+iz]   - tzz[ix*n1+iz-1]) +
								c2*(tzz[ix*n1+iz+1] - tzz[ix*n1+iz-2]));

					vz[ix*n1+iz] *= bnd.tapz[ib-iz];
				}
			}
			/* right top corner */
			if (bnd.rig==4) {
				ixo = mod.ieZx;
				ixe = ixo+bnd.npml;
				ibz = (bnd.npml+izo-1);
				ibx = (ixo);
#pragma omp for private(ix,iz)
				for (ix=ixo; ix<ixe; ix++) {
#pragma simd
					for (iz=izo; iz<ize; iz++) {
						vz[ix*n1+iz] -= roz[ix*n1+iz]*(
									c1*(tzz[ix*n1+iz]   - tzz[ix*n1+iz-1]) +
									c2*(tzz[ix*n1+iz+1] - tzz[ix*n1+iz-2]));
	
						vz[ix*n1+iz]   *= bnd.tapxz[(ix-ibx)*bnd.npml+(ibz-iz)];
					}
				}
			}
			/* left top corner */
			if (bnd.lef==4) {
				ixo = mod.ioZx-bnd.npml;
				ixe = mod.ioZx;
				ibz = (bnd.npml+izo-1);
				ibx = (bnd.npml+ixo-1);
#pragma omp for private(ix,iz)
				for (ix=ixo; ix<ixe; ix++) {
#pragma simd
					for (iz=izo; iz<ize; iz++) {
						vz[ix*n1+iz] -= roz[ix*n1+iz]*(
									c1*(tzz[ix*n1+iz]   - tzz[ix*n1+iz-1]) +
									c2*(tzz[ix*n1+iz+1] - tzz[ix*n1+iz-2]));
						
						vz[ix*n1+iz]   *= bnd.tapxz[(ibx-ix)*bnd.npml+(ibz-iz)];
					}
				}
			}

		}
		else { /* Elastic scheme */
			
			/* Vx field */
			ixo = mod.ioXx;
			ixe = mod.ieXx;
			izo = mod.ioXz-bnd.npml;
			ize = mod.ioXz;

			ib = (bnd.npml+izo-1);
#pragma omp for private(ix,iz)
			for (ix=ixo; ix<ixe; ix++) {
#pragma simd
				for (iz=izo; iz<ize; iz++) {
					vx[ix*n1+iz] -= rox[ix*n1+iz]*(
								c1*(txx[ix*n1+iz]	 - txx[(ix-1)*n1+iz] +
									txz[ix*n1+iz+1]   - txz[ix*n1+iz])	+
								c2*(txx[(ix+1)*n1+iz] - txx[(ix-2)*n1+iz] +
									txz[ix*n1+iz+2]   - txz[ix*n1+iz-1])  );

					vx[ix*n1+iz]   *= bnd.tapx[ib-iz];
				}
			}
			/* right top corner */
			if (bnd.rig==4) {
				ixo = mod.ieXx;
				ixe = ixo+bnd.npml;
				ibz = (bnd.npml+izo-1);
				ibx = (ixo);
#pragma omp for private(ix,iz)
				for (ix=ixo; ix<ixe; ix++) {
#pragma simd
					for (iz=izo; iz<ize; iz++) {
						vx[ix*n1+iz] -= rox[ix*n1+iz]*(
									c1*(txx[ix*n1+iz]	 - txx[(ix-1)*n1+iz] +
										txz[ix*n1+iz+1]   - txz[ix*n1+iz])	+
									c2*(txx[(ix+1)*n1+iz] - txx[(ix-2)*n1+iz] +
										txz[ix*n1+iz+2]   - txz[ix*n1+iz-1])  );
	
						vx[ix*n1+iz]   *= bnd.tapxz[(ix-ibx)*bnd.npml+(ibz-iz)];
					}
				}
			}
			/* left top corner */
			if (bnd.lef==4) {
				ixo = mod.ioXx-bnd.npml;
				ixe = mod.ioXx;
				ibz = (bnd.npml+izo-1);
				ibx = (bnd.npml+ixo-1);
#pragma omp for private(ix,iz)
				for (ix=ixo; ix<ixe; ix++) {
#pragma simd
					for (iz=izo; iz<ize; iz++) {
						vx[ix*n1+iz] -= rox[ix*n1+iz]*(
									c1*(txx[ix*n1+iz]	 - txx[(ix-1)*n1+iz] +
										txz[ix*n1+iz+1]   - txz[ix*n1+iz])	+
									c2*(txx[(ix+1)*n1+iz] - txx[(ix-2)*n1+iz] +
										txz[ix*n1+iz+2]   - txz[ix*n1+iz-1])  );
						
						vx[ix*n1+iz]   *= bnd.tapxz[(ibx-ix)*bnd.npml+(ibz-iz)];
					}
				}
			}

			/* Vz field */
			ixo = mod.ioZx;
			ixe = mod.ieZx;
			izo = mod.ioZz-bnd.npml;
			ize = mod.ioZz;
	
			ib = (bnd.npml+izo-1);
#pragma omp for private (ix, iz) 
			for (ix=ixo; ix<ixe; ix++) {
#pragma simd
				for (iz=izo; iz<ize; iz++) {
					vz[ix*n1+iz] -= roz[ix*n1+iz]*(
								c1*(tzz[ix*n1+iz]	 - tzz[ix*n1+iz-1] +
									txz[(ix+1)*n1+iz] - txz[ix*n1+iz])  +
								c2*(tzz[ix*n1+iz+1]   - tzz[ix*n1+iz-2] +
									txz[(ix+2)*n1+iz] - txz[(ix-1)*n1+iz])  );

					vz[ix*n1+iz] *= bnd.tapz[ib-iz];
				}
			}
			/* right top corner */
			if (bnd.rig==4) {
				ixo = mod.ieZx;
				ixe = ixo+bnd.npml;
				ibz = (bnd.npml+izo-1);
				ibx = (ixo);
#pragma omp for private(ix,iz)
				for (ix=ixo; ix<ixe; ix++) {
#pragma simd
					for (iz=izo; iz<ize; iz++) {
					vz[ix*n1+iz] -= roz[ix*n1+iz]*(
								c1*(tzz[ix*n1+iz]	 - tzz[ix*n1+iz-1] +
									txz[(ix+1)*n1+iz] - txz[ix*n1+iz])  +
								c2*(tzz[ix*n1+iz+1]   - tzz[ix*n1+iz-2] +
									txz[(ix+2)*n1+iz] - txz[(ix-1)*n1+iz])  );
	
						vz[ix*n1+iz]   *= bnd.tapxz[(ix-ibx)*bnd.npml+(ibz-iz)];
					}
				}
			}
			/* left top corner */
			if (bnd.lef==4) {
				ixo = mod.ioZx-bnd.npml;
				ixe = mod.ioZx;
				ibz = (bnd.npml+izo-1);
				ibx = (bnd.npml+ixo-1);
#pragma omp for private(ix,iz)
				for (ix=ixo; ix<ixe; ix++) {
#pragma simd
					for (iz=izo; iz<ize; iz++) {
						vz[ix*n1+iz] -= roz[ix*n1+iz]*(
								c1*(tzz[ix*n1+iz]	 - tzz[ix*n1+iz-1] +
									txz[(ix+1)*n1+iz] - txz[ix*n1+iz])  +
								c2*(tzz[ix*n1+iz+1]   - tzz[ix*n1+iz-2] +
									txz[(ix+2)*n1+iz] - txz[(ix-1)*n1+iz])  );
						
						vz[ix*n1+iz]   *= bnd.tapxz[(ibx-ix)*bnd.npml+(ibz-iz)];
					}
				}
			}

		
		} /* end elastic scheme */
	}
	
	/*********/
	/* Bottom */
	/*********/
	if (bnd.bot==4) {
		
		if (mod.ischeme <= 2) { /* Acoustic scheme */
			
			/* Vx field */
			ixo = mod.ioXx;
			ixe = mod.ieXx;
			izo = mod.ieXz;
			ize = mod.ieXz+bnd.npml;
			
			ib = (ize-bnd.npml);
#pragma omp for private(ix,iz)
			for (ix=ixo; ix<ixe; ix++) {
#pragma simd
				for (iz=izo; iz<ize; iz++) {
					vx[ix*n1+iz] -= rox[ix*n1+iz]*(
								c1*(tzz[ix*n1+iz]	 - tzz[(ix-1)*n1+iz]) +
								c2*(tzz[(ix+1)*n1+iz] - tzz[(ix-2)*n1+iz]));
					vx[ix*n1+iz]   *= bnd.tapx[iz-ib];
				}
			}
			/* right bottom corner */
			if (bnd.rig==4) {
				ixo = mod.ieXx;
				ixe = ixo+bnd.npml;
				ibz = (izo);
				ibx = (ixo);
#pragma omp for private(ix,iz)
				for (ix=ixo; ix<ixe; ix++) {
#pragma simd
					for (iz=izo; iz<ize; iz++) {
						vx[ix*n1+iz] -= rox[ix*n1+iz]*(
									c1*(tzz[ix*n1+iz]	 - tzz[(ix-1)*n1+iz]) +
									c2*(tzz[(ix+1)*n1+iz] - tzz[(ix-2)*n1+iz]));
	
						vx[ix*n1+iz]   *= bnd.tapxz[(ix-ibx)*bnd.npml+(iz-ibz)];
					}
				}
			}
			/* left bottom corner */
			if (bnd.lef==4) {
				ixo = mod.ioXx-bnd.npml;
				ixe = mod.ioXx;
				ibz = (izo);
				ibx = (bnd.npml+ixo-1);
#pragma omp for private(ix,iz)
				for (ix=ixo; ix<ixe; ix++) {
#pragma simd
					for (iz=izo; iz<ize; iz++) {
						vx[ix*n1+iz] -= rox[ix*n1+iz]*(
									c1*(tzz[ix*n1+iz]	 - tzz[(ix-1)*n1+iz]) +
									c2*(tzz[(ix+1)*n1+iz] - tzz[(ix-2)*n1+iz]));
						
						vx[ix*n1+iz]   *= bnd.tapxz[(ibx-ix)*bnd.npml+(iz-ibz)];
					}
				}
			}


			/* Vz field */
			ixo = mod.ioZx;
			ixe = mod.ieZx;
			izo = mod.ieZz;
			ize = mod.ieZz+bnd.npml;
			
			ib = (ize-bnd.npml);
#pragma omp for private (ix, iz) 
			for (ix=ixo; ix<ixe; ix++) {
#pragma simd
				for (iz=izo; iz<ize; iz++) {
					vz[ix*n1+iz] -= roz[ix*n1+iz]*(
								c1*(tzz[ix*n1+iz]   - tzz[ix*n1+iz-1]) +
								c2*(tzz[ix*n1+iz+1] - tzz[ix*n1+iz-2]));
					vz[ix*n1+iz] *= bnd.tapz[iz-ib];
				}
			}
			/* right bottom corner */
			if (bnd.rig==4) {
				ixo = mod.ieZx;
				ixe = ixo+bnd.npml;
				ibz = (izo);
				ibx = (ixo);
#pragma omp for private(ix,iz)
				for (ix=ixo; ix<ixe; ix++) {
#pragma simd
					for (iz=izo; iz<ize; iz++) {
						vz[ix*n1+iz] -= roz[ix*n1+iz]*(
									c1*(tzz[ix*n1+iz]   - tzz[ix*n1+iz-1]) +
									c2*(tzz[ix*n1+iz+1] - tzz[ix*n1+iz-2]));
						
						vz[ix*n1+iz]   *= bnd.tapxz[(ix-ibx)*bnd.npml+(iz-ibz)];
					}
				}
			}
			/* left bottom corner */
			if (bnd.lef==4) {
				ixo = mod.ioZx-bnd.npml;
				ixe = mod.ioZx;
				ibz = (izo);
				ibx = (bnd.npml+ixo-1);
#pragma omp for private(ix,iz)
				for (ix=ixo; ix<ixe; ix++) {
#pragma simd
					for (iz=izo; iz<ize; iz++) {
						vz[ix*n1+iz] -= roz[ix*n1+iz]*(
									c1*(tzz[ix*n1+iz]   - tzz[ix*n1+iz-1]) +
									c2*(tzz[ix*n1+iz+1] - tzz[ix*n1+iz-2]));
						
						vz[ix*n1+iz]   *= bnd.tapxz[(ibx-ix)*bnd.npml+(iz-ibz)];
					}
				}
			}
			
  
		}
		else { /* Elastic scheme */

			/* Vx field */
			ixo = mod.ioXx;
			ixe = mod.ieXx;
			izo = mod.ieXz;
			ize = mod.ieXz+bnd.npml;
			
			ib = (ize-bnd.npml);
#pragma omp for private(ix,iz)
			for (ix=ixo; ix<ixe; ix++) {
#pragma simd
				for (iz=izo; iz<ize; iz++) {
					vx[ix*n1+iz] -= rox[ix*n1+iz]*(
								c1*(txx[ix*n1+iz]	 - txx[(ix-1)*n1+iz] +
									txz[ix*n1+iz+1]   - txz[ix*n1+iz])	+
								c2*(txx[(ix+1)*n1+iz] - txx[(ix-2)*n1+iz] +
									txz[ix*n1+iz+2]   - txz[ix*n1+iz-1])  );

					vx[ix*n1+iz]   *= bnd.tapx[iz-ib];
				}
			}
			/* right bottom corner */
			if (bnd.rig==4) {
				ixo = mod.ieXx;
				ixe = ixo+bnd.npml;
				ibz = (izo);
				ibx = (ixo);
#pragma omp for private(ix,iz)
				for (ix=ixo; ix<ixe; ix++) {
#pragma simd
					for (iz=izo; iz<ize; iz++) {
						vx[ix*n1+iz] -= rox[ix*n1+iz]*(
								c1*(txx[ix*n1+iz]	 - txx[(ix-1)*n1+iz] +
									txz[ix*n1+iz+1]   - txz[ix*n1+iz])	+
								c2*(txx[(ix+1)*n1+iz] - txx[(ix-2)*n1+iz] +
									txz[ix*n1+iz+2]   - txz[ix*n1+iz-1])  );
	
						vx[ix*n1+iz]   *= bnd.tapxz[(ix-ibx)*bnd.npml+(iz-ibz)];
					}
				}
			}
			/* left bottom corner */
			if (bnd.lef==4) {
				

				ixo = mod.ioXx-bnd.npml;
				ixe = mod.ioXx;
				ibz = (izo);
				ibx = (bnd.npml+ixo-1);
				
				
#pragma omp for private(ix,iz)
				for (ix=ixo; ix<ixe; ix++) {
#pragma simd
					for (iz=izo; iz<ize; iz++) {
						vx[ix*n1+iz] -= rox[ix*n1+iz]*(
								c1*(txx[ix*n1+iz]	 - txx[(ix-1)*n1+iz] +
									txz[ix*n1+iz+1]   - txz[ix*n1+iz])	+
								c2*(txx[(ix+1)*n1+iz] - txx[(ix-2)*n1+iz] +
									txz[ix*n1+iz+2]   - txz[ix*n1+iz-1])  );
						
						vx[ix*n1+iz]   *= bnd.tapxz[(ibx-ix)*bnd.npml+(iz-ibz)];
					}
				}
			}
	
			/* Vz field */
			ixo = mod.ioZx;
			ixe = mod.ieZx;
			izo = mod.ieZz;
			ize = mod.ieZz+bnd.npml;
			
			ib = (ize-bnd.npml);
#pragma omp for private (ix, iz) 
			for (ix=ixo; ix<ixe; ix++) {
#pragma simd
				for (iz=izo; iz<ize; iz++) {
					vz[ix*n1+iz] -= roz[ix*n1+iz]*(
								c1*(tzz[ix*n1+iz]	 - tzz[ix*n1+iz-1] +
									txz[(ix+1)*n1+iz] - txz[ix*n1+iz])  +
								c2*(tzz[ix*n1+iz+1]   - tzz[ix*n1+iz-2] +
									txz[(ix+2)*n1+iz] - txz[(ix-1)*n1+iz])  );

					vz[ix*n1+iz] *= bnd.tapz[iz-ib];
				}
			}
 			/* right bottom corner */
			if (bnd.rig==4) {
				ixo = mod.ieZx;
				ixe = ixo+bnd.npml;
				ibz = (izo);
				ibx = (ixo);
#pragma omp for private(ix,iz)
				for (ix=ixo; ix<ixe; ix++) {
#pragma simd
					for (iz=izo; iz<ize; iz++) {
						vz[ix*n1+iz] -= roz[ix*n1+iz]*(
								c1*(tzz[ix*n1+iz]	 - tzz[ix*n1+iz-1] +
									txz[(ix+1)*n1+iz] - txz[ix*n1+iz])  +
								c2*(tzz[ix*n1+iz+1]   - tzz[ix*n1+iz-2] +
									txz[(ix+2)*n1+iz] - txz[(ix-1)*n1+iz])  );
						
						vz[ix*n1+iz]   *= bnd.tapxz[(ix-ibx)*bnd.npml+(iz-ibz)];
					}
				}
			}
			/* left bottom corner */
			if (bnd.lef==4) {
				ixo = mod.ioZx-bnd.npml;
				ixe = mod.ioZx;
				ibz = (izo);
				ibx = (bnd.npml+ixo-1);
#pragma omp for private(ix,iz)
				for (ix=ixo; ix<ixe; ix++) {
#pragma simd
					for (iz=izo; iz<ize; iz++) {
						vz[ix*n1+iz] -= roz[ix*n1+iz]*(
								c1*(tzz[ix*n1+iz]	 - tzz[ix*n1+iz-1] +
									txz[(ix+1)*n1+iz] - txz[ix*n1+iz])  +
								c2*(tzz[ix*n1+iz+1]   - tzz[ix*n1+iz-2] +
									txz[(ix+2)*n1+iz] - txz[(ix-1)*n1+iz])  );
						
						vz[ix*n1+iz]   *= bnd.tapxz[(ibx-ix)*bnd.npml+(iz-ibz)];
					}
				}
			}
 
			
		} /* end elastic scheme */
		
	}
	
	/*********/
	/* Left  */
	/*********/
	if (bnd.lef==4) {
		
		if (mod.ischeme <= 2) { /* Acoustic scheme */
			
			/* Vx field */
			ixo = mod.ioXx-bnd.npml;
			ixe = mod.ioXx;
			izo = mod.ioXz;
			ize = mod.ieXz;
			
			ib = (bnd.npml+ixo-1);
#pragma omp for private(ix,iz)
			for (ix=ixo; ix<ixe; ix++) {
#pragma simd
				for (iz=izo; iz<ize; iz++) {
					vx[ix*n1+iz] -= rox[ix*n1+iz]*(
								c1*(tzz[ix*n1+iz]	 - tzz[(ix-1)*n1+iz]) +
								c2*(tzz[(ix+1)*n1+iz] - tzz[(ix-2)*n1+iz]));
					
					vx[ix*n1+iz]   *= bnd.tapx[ib-ix];
				}
			}
			
			/* Vz field */
			ixo = mod.ioZx-bnd.npml;
			ixe = mod.ioZx;
			izo = mod.ioZz;
			ize = mod.ieZz;

			ib = (bnd.npml+ixo-1);
#pragma omp for private (ix, iz) 
			for (ix=ixo; ix<ixe; ix++) {
#pragma simd
				for (iz=izo; iz<ize; iz++) {
					vz[ix*n1+iz] -= roz[ix*n1+iz]*(
								c1*(tzz[ix*n1+iz]   - tzz[ix*n1+iz-1]) +
								c2*(tzz[ix*n1+iz+1] - tzz[ix*n1+iz-2]));
					
					vz[ix*n1+iz] *= bnd.tapz[ib-ix];
				}
			}

		}
		else { /* Elastic scheme */
			
			/* Vx field */
			ixo = mod.ioXx-bnd.npml;
			ixe = mod.ioXx;
			izo = mod.ioXz;
			ize = mod.ieXz;
			
			ib = (bnd.npml+ixo-1);
#pragma omp for private(ix,iz)
			for (ix=ixo; ix<ixe; ix++) {
#pragma simd
				for (iz=izo; iz<ize; iz++) {
					vx[ix*n1+iz] -= rox[ix*n1+iz]*(
								c1*(txx[ix*n1+iz]	 - txx[(ix-1)*n1+iz] +
									txz[ix*n1+iz+1]   - txz[ix*n1+iz])	+
								c2*(txx[(ix+1)*n1+iz] - txx[(ix-2)*n1+iz] +
									txz[ix*n1+iz+2]   - txz[ix*n1+iz-1])  );
					
					vx[ix*n1+iz]   *= bnd.tapx[ib-ix];
				}
			}
			
			/* Vz field */
			ixo = mod.ioZx-bnd.npml;
			ixe = mod.ioZx;
			izo = mod.ioZz;
			ize = mod.ieZz;
			
			ib = (bnd.npml+ixo-1);
#pragma omp for private (ix, iz) 
			for (ix=ixo; ix<ixe; ix++) {
#pragma simd
				for (iz=izo; iz<ize; iz++) {
					vz[ix*n1+iz] -= roz[ix*n1+iz]*(
								c1*(tzz[ix*n1+iz]	 - tzz[ix*n1+iz-1] +
									txz[(ix+1)*n1+iz] - txz[ix*n1+iz])  +
								c2*(tzz[ix*n1+iz+1]   - tzz[ix*n1+iz-2] +
									txz[(ix+2)*n1+iz] - txz[(ix-1)*n1+iz])  );
					
					vz[ix*n1+iz] *= bnd.tapz[ib-ix];
				}
			}
		} /* end elastic scheme */
		
	}

	/*********/
	/* Right */
	/*********/
	if (bnd.rig==4) {
		
		if (mod.ischeme <= 2) { /* Acoustic scheme */
			
			/* Vx field */
			ixo = mod.ieXx;
			ixe = mod.ieXx+bnd.npml;
			izo = mod.ioXz;
			ize = mod.ieXz;
		
			ib = (ixe-bnd.npml);
#pragma omp for private(ix,iz)
			for (ix=ixo; ix<ixe; ix++) {
#pragma simd
				for (iz=izo; iz<ize; iz++) {
					vx[ix*n1+iz] -= rox[ix*n1+iz]*(
								c1*(tzz[ix*n1+iz]	 - tzz[(ix-1)*n1+iz]) +
								c2*(tzz[(ix+1)*n1+iz] - tzz[(ix-2)*n1+iz]));
	
					vx[ix*n1+iz]   *= bnd.tapx[ix-ib];
				}
			}
		
			/* Vz field */
			ixo = mod.ieZx;
			ixe = mod.ieZx+bnd.npml;
			izo = mod.ioZz;
			ize = mod.ieZz;
			
			ib = (ixe-bnd.npml);
#pragma omp for private (ix, iz) 
			for (ix=ixo; ix<ixe; ix++) {
#pragma simd
				for (iz=izo; iz<ize; iz++) {
					vz[ix*n1+iz] -= roz[ix*n1+iz]*(
								c1*(tzz[ix*n1+iz]   - tzz[ix*n1+iz-1]) +
								c2*(tzz[ix*n1+iz+1] - tzz[ix*n1+iz-2]));
	
					vz[ix*n1+iz] *= bnd.tapz[ix-ib];
				}
			}
		
		}
		else { /* Elastic scheme */
			
			/* Vx field */
			ixo = mod.ieXx;
			ixe = mod.ieXx+bnd.npml;
			izo = mod.ioXz;
			ize = mod.ieXz;
			
			ib = (ixe-bnd.npml);
#pragma omp for private(ix,iz)
			for (ix=ixo; ix<ixe; ix++) {
#pragma simd
				for (iz=izo; iz<ize; iz++) {
					vx[ix*n1+iz] -= rox[ix*n1+iz]*(
								c1*(txx[ix*n1+iz]	 - txx[(ix-1)*n1+iz] +
									txz[ix*n1+iz+1]   - txz[ix*n1+iz])	+
								c2*(txx[(ix+1)*n1+iz] - txx[(ix-2)*n1+iz] +
									txz[ix*n1+iz+2]   - txz[ix*n1+iz-1])  );
	
					vx[ix*n1+iz]   *= bnd.tapx[ix-ib];
				}
			}
			
			/* Vz field */
			ixo = mod.ieZx;
			ixe = mod.ieZx+bnd.npml;
			izo = mod.ioZz;
			ize = mod.ieZz;
			ib = (ixe-bnd.npml);
#pragma omp for private (ix, iz) 
			for (ix=ixo; ix<ixe; ix++) {
#pragma simd
				for (iz=izo; iz<ize; iz++) {
					vz[ix*n1+iz] -= roz[ix*n1+iz]*(
								c1*(tzz[ix*n1+iz]	 - tzz[ix*n1+iz-1] +
									txz[(ix+1)*n1+iz] - txz[ix*n1+iz])  +
								c2*(tzz[ix*n1+iz+1]   - tzz[ix*n1+iz-2] +
									txz[(ix+2)*n1+iz] - txz[(ix-1)*n1+iz])  );
	
					vz[ix*n1+iz] *= bnd.tapz[ix-ib];
				}
			}
		} /* end elastic scheme */

	}

    if ( (npml != 0) && (itime==mod.nt-1) && pml) {
#pragma omp master
{
        if (allocated) {
            cpml_psi_free(&psi_xx); cpml_psi_free(&psi_xz);
            cpml_psi_free(&psi_zz); cpml_psi_free(&psi_zx);
            cpml_coef_free(&cf);
            allocated=0;
        }
}
#pragma omp barrier
    }

	return 0;
} 
	
int boundariesV(modPar mod, bndPar bnd, float *vx, float *vz, float *tzz, float *txx, float *txz, float *rox, float *roz, float *l2m, float *lam, float *mul, int itime, int verbose)
{
/*********************************************************************
	 
	AUTHOR:
	Jan Thorbecke (janth@xs4all.nl)
	 The Netherlands 
	 
***********************************************************************/

	float c1, c2;
	float dp, dvx, dvz;
	int   ix, iz, izp, ib;
    int   n1, n2;
	int   ixo;
    int   npml, pml;
    int   has_lef_pml, has_rig_pml, has_top_pml, has_bot_pml;
    int   k, kz;          /* strip-linear indices used inside the OpenMP loops */
    cpmlCoefStrip psz;    /* scratch coefficient/psi descriptors for the loops */
    float *zz, out_;
    float *p;
    /* Compact strip-based CPML state for the stress update.
     * cfc : CFS coefficients on the cell-centre (P) grid
     * cff : CFS coefficients on the face (Txz) grid
     * psi_p   : memory variables for the pressure/stress update (P grid)
     * psi_t   : memory variables for the shear-stress update (T grid) */
    static cpmlCoef cfc, cff;
    static cpmlPsi psi_p, psi_t;
	static int allocated=0;
    /* Match the interior acoustic4 L2-optimised stencil for ischeme=1 so the
     * CPML convolution cancels the corresponding interior derivative. */
    if (mod.ischeme == 1) {
        c1 = 1.129042f;
        c2 = -0.04301412f;
    }
    else {
        c1 = 9.0/8.0;
        c2 = -1.0/24.0;
    }
    n1  = mod.naz;
    n2  = mod.nax;
    has_lef_pml = (bnd.lef==2);
    has_rig_pml = (bnd.rig==2);
    has_top_pml = (bnd.top==2);
    has_bot_pml = (bnd.bot==2);
    pml = (has_top_pml || has_bot_pml || has_lef_pml || has_rig_pml);

/************************************************************/
/* PML boundaries for acoustic schemes                      */
/* compute all field values in tapered areas				*/
/************************************************************/	
   
    npml=bnd.npml; /* length of pml in grid-points */
    if ( (npml != 0) && (allocated==0) && pml) {
#pragma omp master
{
        cpml_coef_free(&cfc); cpml_coef_free(&cff);
        cpml_psi_free(&psi_p); cpml_psi_free(&psi_t);

        if (mod.ischeme == 1) { /* acoustic: only the cell-centre (P) grid is used */
            cpml_coef_init(&cfc, has_lef_pml, has_rig_pml, has_top_pml, has_bot_pml,
                           n1, n2,
                           mod.ioPx-npml, npml, mod.iePx, npml,
                           mod.ioPz-npml, npml, mod.iePz, npml,
                           mod.ioXx, mod.iePx, mod.ioPz+1, mod.ieXz, 0.5);
            cpml_coef_build(&cfc, mod, bnd, l2m, roz);
            /* one memory variable set on the P grid: x vars in L/R, z vars in T/B */
            cpml_psi_alloc(&psi_p, &cfc, 1, 1);
        }
        else { /* elastic: cell-centre (P) and face (Txz) coefficient grids */
            /* P-grid masks: left/top strips are one cell wider on the inner edge */
            cpml_coef_init(&cfc, has_lef_pml, has_rig_pml, has_top_pml, has_bot_pml,
                           n1, n2,
                           mod.ioPx-npml, npml+1, mod.ieXx, npml,
                           mod.ioPz-npml, npml+1, mod.iePz, npml,
                           mod.ioXx, mod.iePx, mod.ioPz+1, mod.ieXz, 0.5);
            cpml_coef_build(&cfc, mod, bnd, l2m, roz);
            cpml_psi_alloc(&psi_p, &cfc, 1, 1);

            /* T-grid (shear stress): note the top strip is npml-1 wide */
            cpml_coef_init(&cff, has_lef_pml, has_rig_pml, has_top_pml, has_bot_pml,
                           n1, n2,
                           mod.ioTx-npml, npml, mod.ieTx, npml,
                           mod.ioTz-npml, npml-1, mod.ieXz, npml,
                           mod.ioXx, mod.ieXx, mod.ioXz, mod.ieXz, 0.5);
            cpml_coef_build(&cff, mod, bnd, l2m, roz);
            cpml_psi_alloc(&psi_t, &cff, 1, 1);
        }
        allocated = 1;
        if (verbose>=4) vmess("CFS-CPML boundV: compact strips npml=%d n1=%d n2=%d", npml, n1, n2);
}
#pragma omp barrier
    }

    if (mod.ischeme <= 2)  p = tzz;

    if (mod.ischeme == 1 && pml) { /* Acoustic CFS-CPML */

        if (itime == 0) {
#pragma omp master
{
            cpml_psi_zero(&psi_p);
}
#pragma omp barrier
        }

        /* CPML update for pressure on the P-grid.  psi_p.s.L/R hold the dvx
         * (x-axis) convolution, psi_p.s.T/B the dvz (z-axis) convolution.
         * A corner cell belongs to one x-strip and one z-strip and gets both
         * corrections; a side cell keeps the plain derivative on the interior
         * axis.  The macros below resolve the z- and x-axis term per cell. */
        int zmin = ((mod.ioPz-npml)>0?(mod.ioPz-npml):mod.ioPz);
        int zmax = ((mod.iePz+npml)<n1?(mod.iePz+npml):mod.iePz);

        /* z-axis convolution for a cell at (ix,iz); falls back to plain dvz.
         * The acoustic pressure update applies the PREVIOUS memory variable and
         * refreshes it afterwards (matching the leapfrog convention of the
         * acoustic4 pressure kernel). */
        #define CPML_Z_TERM(ix_, iz_, dvz_) \
            ( has_top_pml && (iz_) < mod.ioPz ? \
                ( kz=(ix_)*cfc.zTw + ((iz_)-cfc.zTbase), \
                  psz=cfc.T, zz=psi_p.s.T, \
                  out_=(psz.ik[kz]*(dvz_)+zz[kz]), \
                  zz[kz]=psz.b[kz]*zz[kz]+psz.c[kz]*(dvz_), out_ ) \
            : has_bot_pml && (iz_) >= mod.iePz ? \
                ( kz=(ix_)*cfc.zBw + ((iz_)-cfc.zBbase), \
                  psz=cfc.B, zz=psi_p.s.B, \
                  out_=(psz.ik[kz]*(dvz_)+zz[kz]), \
                  zz[kz]=psz.b[kz]*zz[kz]+psz.c[kz]*(dvz_), out_ ) \
            : (float)(dvz_) )


        if (has_lef_pml) {
#pragma omp for private(ix, iz, dvx, dvz, k, kz, out_) firstprivate(psz, zz) schedule(static)
            for (ix=mod.ioPx-npml; ix<mod.ioPx; ix++) {
                const int l = ix-cfc.xLbase;
                const cpmlCoefStrip cs = cfc.L;
                float *ps = psi_p.s.L;
                for (iz=zmin; iz<zmax; iz++) {
                    int i = ix*n1+iz; k = l*n1+iz;
                    dvx = c1*(vx[(ix+1)*n1+iz] - vx[ix*n1+iz]) +
                          c2*(vx[(ix+2)*n1+iz] - vx[(ix-1)*n1+iz]);
                    dvz = c1*(vz[ix*n1+iz+1] - vz[ix*n1+iz]) +
                          c2*(vz[ix*n1+iz+2] - vz[ix*n1+iz-1]);
                    dvx = cs.ik[k]*dvx + ps[k];                 /* apply previous psi */
                    ps[k] = cs.b[k]*ps[k] + cs.c[k]*( c1*(vx[(ix+1)*n1+iz] - vx[ix*n1+iz]) +
                          c2*(vx[(ix+2)*n1+iz] - vx[(ix-1)*n1+iz]) );
                    dvz = CPML_Z_TERM(ix, iz, dvz);
                    p[i] -= l2m[i]*(dvx + dvz);
                }
            }
        }
        if (has_rig_pml) {
#pragma omp for private(ix, iz, dvx, dvz, k, kz, out_) firstprivate(psz, zz) schedule(static)
            for (ix=mod.iePx; ix<mod.iePx+npml; ix++) {
                const int l = ix-cfc.xRbase;
                const cpmlCoefStrip cs = cfc.R;
                float *ps = psi_p.s.R;
                for (iz=zmin; iz<zmax; iz++) {
                    int i = ix*n1+iz; k = l*n1+iz;
                    dvx = c1*(vx[(ix+1)*n1+iz] - vx[ix*n1+iz]) +
                          c2*(vx[(ix+2)*n1+iz] - vx[(ix-1)*n1+iz]);
                    dvz = c1*(vz[ix*n1+iz+1] - vz[ix*n1+iz]) +
                          c2*(vz[ix*n1+iz+2] - vz[ix*n1+iz-1]);
                    dvx = cs.ik[k]*dvx + ps[k];
                    ps[k] = cs.b[k]*ps[k] + cs.c[k]*( c1*(vx[(ix+1)*n1+iz] - vx[ix*n1+iz]) +
                          c2*(vx[(ix+2)*n1+iz] - vx[(ix-1)*n1+iz]) );
                    dvz = CPML_Z_TERM(ix, iz, dvz);
                    p[i] -= l2m[i]*(dvx + dvz);
                }
            }
        }
        if (has_top_pml) {
#pragma omp for private(ix, iz, dvx, dvz, k, kz, out_) firstprivate(psz, zz) schedule(static)
            for (ix=mod.ioPx; ix<mod.iePx; ix++) {
                const cpmlCoefStrip cs = cfc.T;
                float *ps = psi_p.s.T;
                for (iz=mod.ioPz-npml; iz<mod.ioPz; iz++) {
                    int i = ix*n1+iz; k = ix*cfc.zTw + (iz-cfc.zTbase);
                    dvx = c1*(vx[(ix+1)*n1+iz] - vx[ix*n1+iz]) +
                          c2*(vx[(ix+2)*n1+iz] - vx[(ix-1)*n1+iz]); /* interior x: plain */
                    dvz = c1*(vz[ix*n1+iz+1] - vz[ix*n1+iz]) +
                          c2*(vz[ix*n1+iz+2] - vz[ix*n1+iz-1]);
                    dvz = cs.ik[k]*dvz + ps[k];                 /* apply previous psi */
                    ps[k] = cs.b[k]*ps[k] + cs.c[k]*( c1*(vz[ix*n1+iz+1] - vz[ix*n1+iz]) +
                          c2*(vz[ix*n1+iz+2] - vz[ix*n1+iz-1]) );
                    p[i] -= l2m[i]*(dvx + dvz);
                }
            }
        }
        if (has_bot_pml) {
#pragma omp for private(ix, iz, dvx, dvz, k, kz, out_) firstprivate(psz, zz) schedule(static)
            for (ix=mod.ioPx; ix<mod.iePx; ix++) {
                const cpmlCoefStrip cs = cfc.B;
                float *ps = psi_p.s.B;
                for (iz=mod.iePz; iz<mod.iePz+npml; iz++) {
                    int i = ix*n1+iz; k = ix*cfc.zBw + (iz-cfc.zBbase);
                    dvx = c1*(vx[(ix+1)*n1+iz] - vx[ix*n1+iz]) +
                          c2*(vx[(ix+2)*n1+iz] - vx[(ix-1)*n1+iz]); /* interior x: plain */
                    dvz = c1*(vz[ix*n1+iz+1] - vz[ix*n1+iz]) +
                          c2*(vz[ix*n1+iz+2] - vz[ix*n1+iz-1]);
                    dvz = cs.ik[k]*dvz + ps[k];
                    ps[k] = cs.b[k]*ps[k] + cs.c[k]*( c1*(vz[ix*n1+iz+1] - vz[ix*n1+iz]) +
                          c2*(vz[ix*n1+iz+2] - vz[ix*n1+iz-1]) );
                    p[i] -= l2m[i]*(dvx + dvz);
                }
            }
        }
        #undef CPML_Z_TERM

        /* Fill pressure ghost cells used by 4th-order velocity stencils
         * in the next boundariesP call; keep low/high-index closure symmetric. */

        if (bnd.lef == 2) {
#pragma omp for private(iz)
            for (iz=0; iz<n1; iz++) {
                p[1*n1+iz] = p[2*n1+iz];
                p[0*n1+iz] = p[2*n1+iz];
            }
        }
        if (bnd.top == 2) {
#pragma omp for private(ix)
            for (ix=0; ix<n2; ix++) {
                p[ix*n1+1] = p[ix*n1+2];
                p[ix*n1+0] = p[ix*n1+2];
            }
        }

    } /* end acoustic CFS-CPML */

    if (mod.ischeme == 3 && pml) { /* Elastic CFS-CPML: direct full stress update for PML cells.
         * elastic4 now skips PML cells (ioXx..ieXx range), so txx/tzz/txz in PML cells
         * still hold the previous timestep value. We apply the CPML update directly. */
        if (itime == 0) {
#pragma omp master
{
            cpml_psi_zero(&psi_p);
            cpml_psi_zero(&psi_t);
}
#pragma omp barrier
        }

        int ixe_pml = bnd.rig==2 ? (mod.ieXx+npml<n2 ? mod.ieXx+npml : n2) : mod.iePx;
        int ize_pml = bnd.bot==2 ? (mod.ieXz+npml<n1 ? mod.ieXz+npml : n1) : mod.iePz;
        int zmin = has_top_pml ? mod.ioPz-npml : mod.ioXz;
        int zmax = has_bot_pml ? ize_pml : mod.ieXz;

        /* ---- txx/tzz on the cell-centre (P) grid ---- */
        if (has_lef_pml) {
#pragma omp for private(ix, iz, dvx, dvz, k, kz) schedule(static)
            for (ix=mod.ioPx-npml; ix<mod.ioXx; ix++) {
                const int l = ix-cfc.xLbase;
                const cpmlCoefStrip csx = cfc.L;
                float *psx = psi_p.s.L;
                for (iz=zmin; iz<zmax; iz++) {
                    int i = ix*n1+iz;
                    dvx = c1*(vx[(ix+1)*n1+iz] - vx[ix*n1+iz]) +
                          c2*(vx[(ix+2)*n1+iz] - vx[(ix-1)*n1+iz]);
                    dvz = c1*(vz[ix*n1+iz+1]   - vz[ix*n1+iz]) +
                          c2*(vz[ix*n1+iz+2]   - vz[ix*n1+iz-1]);
                    k = l*n1+iz;
                    psx[k] = csx.b[k]*psx[k] + csx.c[k]*dvx;
                    dvx = csx.ik[k]*dvx + psx[k];
                    if (has_top_pml && iz < mod.ioXz) {
                        kz = ix*cfc.zTw + (iz-cfc.zTbase);
                        float *psz = psi_p.s.T;
                        psz[kz] = cfc.T.b[kz]*psz[kz] + cfc.T.c[kz]*dvz;
                        dvz = cfc.T.ik[kz]*dvz + psz[kz];
                    }
                    else if (has_bot_pml && iz >= mod.ieXz) {
                        kz = ix*cfc.zBw + (iz-cfc.zBbase);
                        float *psz = psi_p.s.B;
                        psz[kz] = cfc.B.b[kz]*psz[kz] + cfc.B.c[kz]*dvz;
                        dvz = cfc.B.ik[kz]*dvz + psz[kz];
                    }
                    txx[i] -= l2m[i]*dvx + lam[i]*dvz;
                    tzz[i] -= l2m[i]*dvz + lam[i]*dvx;
                }
            }
        }
        if (has_rig_pml) {
#pragma omp for private(ix, iz, dvx, dvz, k, kz) schedule(static)
            for (ix=mod.ieXx; ix<mod.ieXx+npml; ix++) {
                const int l = ix-cfc.xRbase;
                const cpmlCoefStrip csx = cfc.R;
                float *psx = psi_p.s.R;
                for (iz=zmin; iz<zmax; iz++) {
                    int i = ix*n1+iz;
                    dvx = c1*(vx[(ix+1)*n1+iz] - vx[ix*n1+iz]) +
                          c2*(vx[(ix+2)*n1+iz] - vx[(ix-1)*n1+iz]);
                    dvz = c1*(vz[ix*n1+iz+1]   - vz[ix*n1+iz]) +
                          c2*(vz[ix*n1+iz+2]   - vz[ix*n1+iz-1]);
                    k = l*n1+iz;
                    psx[k] = csx.b[k]*psx[k] + csx.c[k]*dvx;
                    dvx = csx.ik[k]*dvx + psx[k];
                    if (has_top_pml && iz < mod.ioXz) {
                        kz = ix*cfc.zTw + (iz-cfc.zTbase);
                        float *psz = psi_p.s.T;
                        psz[kz] = cfc.T.b[kz]*psz[kz] + cfc.T.c[kz]*dvz;
                        dvz = cfc.T.ik[kz]*dvz + psz[kz];
                    }
                    else if (has_bot_pml && iz >= mod.ieXz) {
                        kz = ix*cfc.zBw + (iz-cfc.zBbase);
                        float *psz = psi_p.s.B;
                        psz[kz] = cfc.B.b[kz]*psz[kz] + cfc.B.c[kz]*dvz;
                        dvz = cfc.B.ik[kz]*dvz + psz[kz];
                    }
                    txx[i] -= l2m[i]*dvx + lam[i]*dvz;
                    tzz[i] -= l2m[i]*dvz + lam[i]*dvx;
                }
            }
        }
        if (has_top_pml) {
#pragma omp for private(ix, iz, dvx, dvz, kz) schedule(static)
            for (ix=mod.ioXx; ix<mod.ieXx; ix++) {
                const cpmlCoefStrip csz = cfc.T;
                float *psz = psi_p.s.T;
                for (iz=mod.ioPz-npml; iz<mod.ioXz; iz++) {
                    int i = ix*n1+iz;
                    dvx = c1*(vx[(ix+1)*n1+iz] - vx[ix*n1+iz]) +
                          c2*(vx[(ix+2)*n1+iz] - vx[(ix-1)*n1+iz]); /* interior x: plain */
                    dvz = c1*(vz[ix*n1+iz+1]   - vz[ix*n1+iz]) +
                          c2*(vz[ix*n1+iz+2]   - vz[ix*n1+iz-1]);
                    kz = ix*cfc.zTw + (iz-cfc.zTbase);
                    psz[kz] = csz.b[kz]*psz[kz] + csz.c[kz]*dvz;
                    dvz = csz.ik[kz]*dvz + psz[kz];
                    txx[i] -= l2m[i]*dvx + lam[i]*dvz;
                    tzz[i] -= l2m[i]*dvz + lam[i]*dvx;
                }
            }
        }
        if (has_bot_pml) {
#pragma omp for private(ix, iz, dvx, dvz, kz) schedule(static)
            for (ix=mod.ioXx; ix<mod.ieXx; ix++) {
                const cpmlCoefStrip csz = cfc.B;
                float *psz = psi_p.s.B;
                for (iz=mod.iePz; iz<mod.ieXz+npml; iz++) {
                    int i = ix*n1+iz;
                    dvx = c1*(vx[(ix+1)*n1+iz] - vx[ix*n1+iz]) +
                          c2*(vx[(ix+2)*n1+iz] - vx[(ix-1)*n1+iz]); /* interior x: plain */
                    dvz = c1*(vz[ix*n1+iz+1]   - vz[ix*n1+iz]) +
                          c2*(vz[ix*n1+iz+2]   - vz[ix*n1+iz-1]);
                    kz = ix*cfc.zBw + (iz-cfc.zBbase);
                    psz[kz] = csz.b[kz]*psz[kz] + csz.c[kz]*dvz;
                    dvz = csz.ik[kz]*dvz + psz[kz];
                    txx[i] -= l2m[i]*dvx + lam[i]*dvz;
                    tzz[i] -= l2m[i]*dvz + lam[i]*dvx;
                }
            }
        }

        /* ---- txz on the face (T) grid ---- */
        zmin = has_top_pml ? mod.ioTz-npml : mod.ioXz;
        zmax = has_bot_pml ? (mod.ieXz+npml<n1 ? mod.ieXz+npml : n1) : mod.ieXz;
        if (has_lef_pml) {
#pragma omp for private(ix, iz, dvx, dvz, k, kz) schedule(static)
            for (ix=mod.ioTx-npml; ix<mod.ioTx; ix++) {
                const int l = ix-cff.xLbase;
                const cpmlCoefStrip csx = cff.L;
                float *psx = psi_t.s.L;
                for (iz=zmin; iz<zmax; iz++) {
                    int i = ix*n1+iz;
                    dvz = c1*(vz[ix*n1+iz]     - vz[(ix-1)*n1+iz]) +
                          c2*(vz[(ix+1)*n1+iz] - vz[(ix-2)*n1+iz]);
                    dvx = c1*(vx[ix*n1+iz]   - vx[ix*n1+iz-1]) +
                          c2*(vx[ix*n1+iz+1] - vx[ix*n1+iz-2]);
                    k = l*n1+iz;
                    psx[k] = csx.b[k]*psx[k] + csx.c[k]*dvz;
                    dvz = csx.ik[k]*dvz + psx[k];
                    if (has_top_pml && iz < mod.ioXz) {
                        kz = ix*cff.zTw + (iz-cff.zTbase);
                        float *psz = psi_t.s.T;
                        psz[kz] = cff.T.b[kz]*psz[kz] + cff.T.c[kz]*dvx;
                        dvx = cff.T.ik[kz]*dvx + psz[kz];
                    }
                    else if (has_bot_pml && iz >= mod.ieXz) {
                        kz = ix*cff.zBw + (iz-cff.zBbase);
                        float *psz = psi_t.s.B;
                        psz[kz] = cff.B.b[kz]*psz[kz] + cff.B.c[kz]*dvx;
                        dvx = cff.B.ik[kz]*dvx + psz[kz];
                    }
                    txz[i] -= mul[i]*(dvx + dvz);
                }
            }
        }
        if (has_rig_pml) {
#pragma omp for private(ix, iz, dvx, dvz, k, kz) schedule(static)
            for (ix=mod.ieTx; ix<mod.ieXx+npml; ix++) {
                const int l = ix-cff.xRbase;
                const cpmlCoefStrip csx = cff.R;
                float *psx = psi_t.s.R;
                for (iz=zmin; iz<zmax; iz++) {
                    int i = ix*n1+iz;
                    dvz = c1*(vz[ix*n1+iz]     - vz[(ix-1)*n1+iz]) +
                          c2*(vz[(ix+1)*n1+iz] - vz[(ix-2)*n1+iz]);
                    dvx = c1*(vx[ix*n1+iz]   - vx[ix*n1+iz-1]) +
                          c2*(vx[ix*n1+iz+1] - vx[ix*n1+iz-2]);
                    k = l*n1+iz;
                    psx[k] = csx.b[k]*psx[k] + csx.c[k]*dvz;
                    dvz = csx.ik[k]*dvz + psx[k];
                    if (has_top_pml && iz < mod.ioXz) {
                        kz = ix*cff.zTw + (iz-cff.zTbase);
                        float *psz = psi_t.s.T;
                        psz[kz] = cff.T.b[kz]*psz[kz] + cff.T.c[kz]*dvx;
                        dvx = cff.T.ik[kz]*dvx + psz[kz];
                    }
                    else if (has_bot_pml && iz >= mod.ieXz) {
                        kz = ix*cff.zBw + (iz-cff.zBbase);
                        float *psz = psi_t.s.B;
                        psz[kz] = cff.B.b[kz]*psz[kz] + cff.B.c[kz]*dvx;
                        dvx = cff.B.ik[kz]*dvx + psz[kz];
                    }
                    txz[i] -= mul[i]*(dvx + dvz);
                }
            }
        }
        if (has_top_pml) {
#pragma omp for private(ix, iz, dvx, dvz, kz) schedule(static)
            for (ix=mod.ioTx; ix<mod.ieTx; ix++) {
                const cpmlCoefStrip csz = cff.T;
                float *psz = psi_t.s.T;
                for (iz=mod.ioTz-npml; iz<mod.ioXz; iz++) {
                    int i = ix*n1+iz;
                    dvz = c1*(vz[ix*n1+iz]     - vz[(ix-1)*n1+iz]) +
                          c2*(vz[(ix+1)*n1+iz] - vz[(ix-2)*n1+iz]); /* interior x: plain */
                    dvx = c1*(vx[ix*n1+iz]   - vx[ix*n1+iz-1]) +
                          c2*(vx[ix*n1+iz+1] - vx[ix*n1+iz-2]);
                    kz = ix*cff.zTw + (iz-cff.zTbase);
                    psz[kz] = csz.b[kz]*psz[kz] + csz.c[kz]*dvx;
                    dvx = csz.ik[kz]*dvx + psz[kz];
                    txz[i] -= mul[i]*(dvx + dvz);
                }
            }
        }
        if (has_bot_pml) {
#pragma omp for private(ix, iz, dvx, dvz, kz) schedule(static)
            for (ix=mod.ioTx; ix<mod.ieTx; ix++) {
                const cpmlCoefStrip csz = cff.B;
                float *psz = psi_t.s.B;
                for (iz=mod.ieXz; iz<mod.ieXz+npml; iz++) {
                    int i = ix*n1+iz;
                    dvz = c1*(vz[ix*n1+iz]     - vz[(ix-1)*n1+iz]) +
                          c2*(vz[(ix+1)*n1+iz] - vz[(ix-2)*n1+iz]); /* interior x: plain */
                    dvx = c1*(vx[ix*n1+iz]   - vx[ix*n1+iz-1]) +
                          c2*(vx[ix*n1+iz+1] - vx[ix*n1+iz-2]);
                    kz = ix*cff.zBw + (iz-cff.zBbase);
                    psz[kz] = csz.b[kz]*psz[kz] + csz.c[kz]*dvx;
                    dvx = csz.ik[kz]*dvx + psz[kz];
                    txz[i] -= mul[i]*(dvx + dvz);
                }
            }
        }

    } /* end elastic CFS-CPML */


/****************************************************************/	
/* compute fields inside tapered boundaries                     */
/****************************************************************/

    if (bnd.lef==4) {
#pragma omp for private(ix, iz, dvx, dvz) schedule(static)
        for (ix=mod.ioPx-npml;ix<mod.ioPx;ix++) {
            for (iz=mod.ioPz;iz<mod.iePz;iz++) {
                p[ix*n1+iz] -= l2m[ix*n1+iz]*(
                    c1*(vx[(ix+1)*n1+iz] - vx[ix*n1+iz]) +
                    c2*(vx[(ix+2)*n1+iz] - vx[(ix-1)*n1+iz]) +
                    c1*(vz[ix*n1+iz+1]   - vz[ix*n1+iz]) +
                    c2*(vz[ix*n1+iz+2]   - vz[ix*n1+iz-1]));
            }
        }
        if (mod.ischeme > 2) {
#pragma omp for private(ix, iz, dvx, dvz) schedule(static)
            for (ix=mod.ioTx-npml; ix<mod.ioTx; ix++) {
                for (iz=mod.ioPz;iz<mod.iePz;iz++) {
                    dvx = c1*(vx[(ix+1)*n1+iz] - vx[ix*n1+iz]) +
                          c2*(vx[(ix+2)*n1+iz] - vx[(ix-1)*n1+iz]);
                    dvz = c1*(vz[ix*n1+iz+1]   - vz[ix*n1+iz]) +
                          c2*(vz[ix*n1+iz+2]   - vz[ix*n1+iz-1]);
                    txx[ix*n1+iz] -= l2m[ix*n1+iz]*dvx + lam[ix*n1+iz]*dvz;
                    tzz[ix*n1+iz] -= l2m[ix*n1+iz]*dvz + lam[ix*n1+iz]*dvx;
                    txz[ix*n1+iz] -= mul[ix*n1+iz]*(
                            c1*(vx[ix*n1+iz]     - vx[ix*n1+iz-1] +
                                vz[ix*n1+iz]     - vz[(ix-1)*n1+iz]) +
                            c2*(vx[ix*n1+iz+1]   - vx[ix*n1+iz-2] +
                                vz[(ix+1)*n1+iz] - vz[(ix-2)*n1+iz]) );
                }
            }
        }
    }
    if (bnd.rig==4) {
#pragma omp for private(ix, iz, dvx, dvz) schedule(static)
        for (ix=mod.iePx;ix<mod.iePx+npml;ix++) {
            for (iz=mod.ioPz;iz<mod.iePz;iz++) {
                p[ix*n1+iz] -= l2m[ix*n1+iz]*(
                    c1*(vx[(ix+1)*n1+iz] - vx[ix*n1+iz]) +
                    c2*(vx[(ix+2)*n1+iz] - vx[(ix-1)*n1+iz]) +
                    c1*(vz[ix*n1+iz+1]   - vz[ix*n1+iz]) +
                    c2*(vz[ix*n1+iz+2]   - vz[ix*n1+iz-1]));
            }
        }
        if (mod.ischeme > 2) {
#pragma omp for private(ix, iz, dvx, dvz) schedule(static)
            for (ix=mod.ieTx; ix<mod.ieTx+npml; ix++) {
                for (iz=mod.ioPz;iz<mod.iePz;iz++) {
                    dvx = c1*(vx[(ix+1)*n1+iz] - vx[ix*n1+iz]) +
                          c2*(vx[(ix+2)*n1+iz] - vx[(ix-1)*n1+iz]);
                    dvz = c1*(vz[ix*n1+iz+1]   - vz[ix*n1+iz]) +
                          c2*(vz[ix*n1+iz+2]   - vz[ix*n1+iz-1]);
                    txx[ix*n1+iz] -= l2m[ix*n1+iz]*dvx + lam[ix*n1+iz]*dvz;
                    tzz[ix*n1+iz] -= l2m[ix*n1+iz]*dvz + lam[ix*n1+iz]*dvx;
                    txz[ix*n1+iz] -= mul[ix*n1+iz]*(
                            c1*(vx[ix*n1+iz]     - vx[ix*n1+iz-1] +
                                vz[ix*n1+iz]     - vz[(ix-1)*n1+iz]) +
                            c2*(vx[ix*n1+iz+1]   - vx[ix*n1+iz-2] +
                                vz[(ix+1)*n1+iz] - vz[(ix-2)*n1+iz]) );
                }
            }
        }
    }
    if (bnd.top==4) {
#pragma omp for private(ix, iz, dvx, dvz) schedule(static)
        for (ix=(mod.ioPx-npml<0 ? mod.ioPx: mod.ioPx-npml);ix<(mod.iePx+npml<n2 ? mod.iePx+npml: mod.iePx);ix++) {
            for (iz=mod.ioPz-npml;iz<mod.ioPz;iz++) {
                p[ix*n1+iz] -= l2m[ix*n1+iz]*(
                    c1*(vx[(ix+1)*n1+iz] - vx[ix*n1+iz]) +
                    c2*(vx[(ix+2)*n1+iz] - vx[(ix-1)*n1+iz]) +
                    c1*(vz[ix*n1+iz+1]   - vz[ix*n1+iz]) +
                    c2*(vz[ix*n1+iz+2]   - vz[ix*n1+iz-1]));
            }
        }
        if (mod.ischeme > 2) {
#pragma omp for private(ix, iz, dvx, dvz) schedule(static)
            for (ix=(mod.ioTx-npml<0 ? mod.ioTx: mod.ioTx-npml);ix<(mod.ieTx+npml<n2 ? mod.ieTx+npml: mod.ieTx);ix++) {
                for (iz=mod.ioPz-npml;iz<mod.ioPz;iz++) {
                    dvx = c1*(vx[(ix+1)*n1+iz] - vx[ix*n1+iz]) +
                          c2*(vx[(ix+2)*n1+iz] - vx[(ix-1)*n1+iz]);
                    dvz = c1*(vz[ix*n1+iz+1]   - vz[ix*n1+iz]) +
                          c2*(vz[ix*n1+iz+2]   - vz[ix*n1+iz-1]);
                    txx[ix*n1+iz] -= l2m[ix*n1+iz]*dvx + lam[ix*n1+iz]*dvz;
                    tzz[ix*n1+iz] -= l2m[ix*n1+iz]*dvz + lam[ix*n1+iz]*dvx;
                    txz[ix*n1+iz] -= mul[ix*n1+iz]*(
                            c1*(vx[ix*n1+iz]     - vx[ix*n1+iz-1] +
                                vz[ix*n1+iz]     - vz[(ix-1)*n1+iz]) +
                            c2*(vx[ix*n1+iz+1]   - vx[ix*n1+iz-2] +
                                vz[(ix+1)*n1+iz] - vz[(ix-2)*n1+iz]) );
                }
            }
        }
    }
    if (bnd.bot==4) {
#pragma omp for private(ix, iz, dvx, dvz) schedule(static)
        for (ix=(mod.ioPx-npml<0 ? mod.ioPx: mod.ioPx-npml);ix<(mod.iePx+npml<n2 ? mod.iePx+npml: mod.iePx);ix++) {
            for (iz=mod.iePz;iz<mod.iePz+npml;iz++) {
                p[ix*n1+iz] -= l2m[ix*n1+iz]*(
                    c1*(vx[(ix+1)*n1+iz] - vx[ix*n1+iz]) +
                    c2*(vx[(ix+2)*n1+iz] - vx[(ix-1)*n1+iz]) +
                    c1*(vz[ix*n1+iz+1]   - vz[ix*n1+iz]) +
                    c2*(vz[ix*n1+iz+2]   - vz[ix*n1+iz-1]));
            }
        }
        if (mod.ischeme > 2) {
#pragma omp for private(ix, iz, dvx, dvz) schedule(static)
            for (ix=(mod.ioTx-npml<0 ? mod.ioTx: mod.ioTx-npml);ix<(mod.ieTx+npml<n2 ? mod.ieTx+npml: mod.ieTx);ix++) {
                for (iz=mod.iePz;iz<mod.iePz+npml;iz++) {
                    dvx = c1*(vx[(ix+1)*n1+iz] - vx[ix*n1+iz]) +
                          c2*(vx[(ix+2)*n1+iz] - vx[(ix-1)*n1+iz]);
                    dvz = c1*(vz[ix*n1+iz+1]   - vz[ix*n1+iz]) +
                          c2*(vz[ix*n1+iz+2]   - vz[ix*n1+iz-1]);
                    txx[ix*n1+iz] -= l2m[ix*n1+iz]*dvx + lam[ix*n1+iz]*dvz;
                    tzz[ix*n1+iz] -= l2m[ix*n1+iz]*dvz + lam[ix*n1+iz]*dvx;
                    txz[ix*n1+iz] -= mul[ix*n1+iz]*(
                            c1*(vx[ix*n1+iz]     - vx[ix*n1+iz-1] +
                                vz[ix*n1+iz]     - vz[(ix-1)*n1+iz]) +
                            c2*(vx[ix*n1+iz+1]   - vx[ix*n1+iz-2] +
                                vz[(ix+1)*n1+iz] - vz[(ix-2)*n1+iz]) );
                }
            }
        }
    }


	
/****************************************************************/	
/* Free surface: calculate free surface conditions for stresses */
/****************************************************************/

	
	ixo = mod.ioPx;

	if (mod.ischeme <= 2) { /* Acoustic scheme */
        int zmin = ((mod.ioPz-npml)>0?(mod.ioPz-npml):mod.ioPz);
        int zmax = ((mod.iePz+npml)<n1?(mod.iePz+npml):mod.iePz);
		if (bnd.top==1) { /* free(1) moving(5) surface at top */
#pragma omp	for private (ix, iz) nowait
            for (ix=((mod.ioPx-npml)>0?(mod.ioPx-npml):mod.ioPx); ix<((mod.iePx+npml)<n2?(mod.iePx+npml):mod.iePx); ix++) {
				iz = bnd.surface[ix];
				tzz[ix*n1+iz] = 0.0;
                //vz[ix*n1+iz] = -vz[ix*n1+iz+1];
                //vz[ix*n1+iz-1] = -vz[ix*n1+iz+2];

			}
		}
		if (bnd.rig==1) { /* free surface at right */
#pragma omp	for private (iz) nowait
			for (iz=zmin; iz<zmax; iz++) {
				tzz[(mod.iePx-1)*n1+iz] = 0.0;
			}
		}
		if (bnd.bot==1) { /* free surface at bottom */
#pragma omp	for private (ix) nowait
            for (ix=((mod.ioPx-npml)>0?(mod.ioPx-npml):mod.ioPx); ix<((mod.iePx+npml)<n2?(mod.iePx+npml):mod.iePx); ix++) {
				tzz[ix*n1+mod.iePz-1] = 0.0;
			}
		}
		if (bnd.lef==1) { /* free surface at left */
#pragma omp	for private (iz) nowait
			for (iz=zmin; iz<zmax; iz++) {
				tzz[(mod.ioPx)*n1+iz] = 0.0;
			}
		}
	}
	else { /* Elastic scheme */

/* The implementation for a topgraphy surface is not yet correct */
		
		/* Free surface: calculate free surface conditions for stresses 
		 *	 Conditions (for upper boundary):
		 *	 1. Tzz = 0
		 *	 2. Txz = 0
		 *	 3. Txx: remove term with dVz/dz, computed in e2/e4 routines
		 *			 and add extra term with dVx/dx,
		 *			 corresponding to free-surface condition for Txx.
		 *			 In this way, dVz/dz is not needed in computing Txx
		 *			 on the upper stress free boundary. Other boundaries
		 *			 are treated similar.
		 *			 For the 4th order schemes, the whole virtual boundary
		 *			 must be taken into account in the removal terms, 
		 *			 because the algorithm sets
		 *			 velocities on this boundary!
		 *
		 *	Compute the velocities on the virtual boundary to make interpolation
		 *	possible for receivers. 
		 */
		
		if (bnd.top==1) { /* free surface at top */
			izp = bnd.surface[ixo];
#pragma omp for private (ix, iz) 
			for (ix=mod.ioPx; ix<mod.iePx; ix++) {
				iz = bnd.surface[ix];
				if ( izp==iz ) {
					/* clear normal pressure */
					tzz[ix*n1+iz] = 0.0;
				}
				izp=iz;
			}

			izp = bnd.surface[ixo];
#pragma omp for private (ix, iz) 
			for (ix=mod.ioTx; ix<mod.ieTx; ix++) {
				iz = bnd.surface[ix];
				if ( izp==iz ) {
					/* assure that txz=0 on boundary by filling virtual boundary */
					txz[ix*n1+iz] = -txz[ix*n1+iz+1];
					/* extra line of txz has to be copied */
					txz[ix*n1+iz-1] = -txz[ix*n1+iz+2];
				}
				izp=iz;
			}

			/* calculate txx on top stress-free boundary */
			izp = bnd.surface[ixo];
#pragma omp for private (ix, iz, dp, dvx) 
			for (ix=mod.ioPx; ix<mod.iePx; ix++) {
				iz = bnd.surface[ix];
				if ( izp==iz ) {
					if (l2m[ix*n1+iz]!=0.0) {
						dp = l2m[ix*n1+iz]-lam[ix*n1+iz]*lam[ix*n1+iz]/l2m[ix*n1+iz];
						dvx = c1*(vx[(ix+1)*n1+iz] - vx[(ix)*n1+iz]) +
						  	c2*(vx[(ix+2)*n1+iz] - vx[(ix-1)*n1+iz]);
						txx[ix*n1+iz] = -dvx*dp;
					}
				}
				izp=iz;
			}
			
			/* if surface has also left or right edges */
			izp = bnd.surface[ixo];
#pragma omp for private (ix, iz, dp, dvz) 
			for (ix=mod.ioPx+1; ix<mod.iePx; ix++) {
				iz = bnd.surface[ix-1];
				if ( izp < iz ) { /* right boundary */
					/* clear normal pressure */
					txx[ix*n1+iz] = 0.0;
					if ( (iz-izp) >= 2 ) { /* VR point */
						/* assure that txz=0 on boundary */
						txz[(ix+1)*n1+iz] = -txz[ix*n1+iz];
						txz[(ix+2)*n1+iz] = -txz[(ix-1)*n1+iz] ;
						/* calculate tzz on right stress-free boundary */
						if (l2m[ix*n1+iz]!=0.0) {
							dvz = c1*(vz[ix*n1+iz+1] - vz[ix*n1+iz]) +
							c2*(vz[ix*n1+iz+2] - vz[ix*n1+iz-1]);
							dp = l2m[ix*n1+iz]-lam[ix*n1+iz]*lam[ix*n1+iz]/l2m[ix*n1+iz];
							tzz[ix*n1+iz] = -dvz*dp;
						}
					}
				} /* end if right */
				else if ( izp > iz ) { /* left boundary */
					/* clear normal pressure */
					txx[ix*n1+iz] = 0.0;
					/* assure that txz=0 on boundary */
					txz[(ix-1)*n1+iz] = -txz[ix*n1+iz];
					/* extra line of txz has to be copied */
					txz[(ix-2)*n1+iz] = -txz[(ix+1)*n1+iz] ;
					/* calculate tzz on left stress-free boundary */
					dvz = c1*(vz[ix*n1+iz+1] - vz[ix*n1+iz]) +
					c2*(vz[ix*n1+iz+2] - vz[ix*n1+iz-1]);
					if (l2m[ix*n1+iz]!=0.0) {
						dp = l2m[ix*n1+iz]-lam[ix*n1+iz]*lam[ix*n1+iz]/l2m[ix*n1+iz];
				   		tzz[ix*n1+iz] = -dvz*dp;
					}
				} /* end if left */
				izp=iz;
			} /* end ix loop */
		}
		
		
		if (bnd.rig==1) { /* free surface at right */
			ix = mod.iePx;
#pragma omp for private (iz) 
			for (iz=mod.ioPz; iz<mod.iePz; iz++) {
				/* clear normal pressure */
				txx[ix*n1+iz] = 0.0;
			}
#pragma omp for private (iz) 
			for (iz=mod.ioTz; iz<mod.ieTz; iz++) {
				/* assure that txz=0 on boundary by filling virtual boundary */
				txz[(ix+1)*n1+iz] = -txz[(ix)*n1+iz];
				/* extra line of txz has to be copied */
				txz[(ix+2)*n1+iz] = -txz[(ix-1)*n1+iz] ;
			}
			/* calculate tzz on right stress-free boundary */
#pragma omp for private (iz) 
			for (iz=mod.ioPz; iz<mod.iePz; iz++) {
				dvz = c1*(vz[(ix)*n1+iz+1] - vz[(ix)*n1+iz]) +
					  c2*(vz[(ix)*n1+iz+2] - vz[(ix)*n1+iz-1]);
				if (l2m[ix*n1+iz]!=0.0) {
					dp = l2m[(ix)*n1+iz]-lam[(ix)*n1+iz]*lam[(ix)*n1+iz]/l2m[(ix)*n1+iz];
					tzz[(ix)*n1+iz] = -dvz*dp;
				}
			}
		}
		
		
		if (bnd.bot==1) { /* free surface at bottom */
			iz = mod.iePz;
#pragma omp for private (ix) 
			for (ix=mod.ioPx; ix<mod.iePx; ix++) {
				/* clear normal pressure */
				tzz[ix*n1+iz] = 0.0;
			}
#pragma omp for private (ix) 
			for (ix=mod.ioTx; ix<mod.ieTx; ix++) {
				/* assure that txz=0 on boundary by filling virtual boundary */
				txz[ix*n1+iz+1] = -txz[ix*n1+iz];
				/* extra line of txz has to be copied */
				txz[ix*n1+iz+2] = -txz[ix*n1+iz-1];
			}
			/* calculate txx on bottom stress-free boundary */
#pragma omp for private (ix) 
			for (ix=mod.ioPx; ix<mod.iePx; ix++) {
				dvx = c1*(vx[(ix+1)*n1+iz] - vx[ix*n1+iz]) +
					  c2*(vx[(ix+2)*n1+iz] - vx[(ix-1)*n1+iz]);
				if (l2m[ix*n1+iz]!=0.0) {
					dp = l2m[ix*n1+iz]-lam[ix*n1+iz]*lam[ix*n1+iz]/l2m[ix*n1+iz];
					txx[ix*n1+iz] = -dvx*dp;
				}
			}
		}
		
		if (bnd.lef==1) { /* free surface at left */
			ix = mod.ioPx;
#pragma omp for private (iz) 
			for (iz=mod.ioPz; iz<mod.iePz; iz++) {
				/* clear normal pressure */
				txx[ix*n1+iz] = 0.0;
			}
#pragma omp for private (iz) 
			for (iz=mod.ioTz; iz<mod.ieTz; iz++) {
				/* assure that txz=0 on boundary by filling virtual boundary */
				txz[(ix)*n1+iz] = -txz[(ix+1)*n1+iz];
				/* extra line of txz has to be copied */
				txz[(ix-1)*n1+iz] = -txz[(ix+2)*n1+iz] ;
			}
			/* calculate tzz on left stress-free boundary */
#pragma omp for private (iz) 
			for (iz=mod.ioPz; iz<mod.iePz; iz++) {
				dvz = c1*(vz[ix*n1+iz+1] - vz[ix*n1+iz]) +
					  c2*(vz[ix*n1+iz+2] - vz[ix*n1+iz-1]);
				if (l2m[ix*n1+iz]!=0.0) {
					dp = l2m[ix*n1+iz]-lam[ix*n1+iz]*lam[ix*n1+iz]/l2m[ix*n1+iz];
					tzz[ix*n1+iz] = -dvz*dp;
				}
			}
		}
	}
	
    if ( (npml != 0) && (itime==mod.nt-1) && pml) {
#pragma omp master
{
        if (allocated) {
            cpml_psi_free(&psi_p); cpml_psi_free(&psi_t);
            cpml_coef_free(&cfc); cpml_coef_free(&cff);
            allocated=0;
        }
}
#pragma omp barrier
    }

	return 0;
}
