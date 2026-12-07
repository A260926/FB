/*
 * text_path_test.c -- verification for nvgTextPath().
 *
 * Build (see task_support/check.sh target):
 *   cc -std=c99 -O2 -DNVG_NO_STB -Isrc src/nanovg.c task_support/text_path_test.c -lm
 *
 * The test plugs a recording render backend into NanoVG (same NVGparams
 * interface used by task_support/baseline.c). Every fill/stroke/triangle call
 * copies the geometry NanoVG hands to the backend, so the checks exercise the
 * real path subdivision and rendering pipeline rather than counting return
 * values or path entries alone.
 *
 * Covered observations:
 *  - nvgTextPath() return cursor vs nvgText() at unit transform / DPR=1
 *  - Roboto B / O inner and outer contours, hole winding-number cancellation
 *  - accented letters (A-acute / e-acute) keep separate solid accents
 *  - space advances the pen but emits no contour; position after a space
 *  - UTF-8 [string,end) cutoff semantics and return parity
 *  - fallback to NotoEmoji U+1F600 with real 9-contour outline
 *  - pre-existing sub-path + two appends, non-uniform scale / skew / reflection
 *  - DPR 1 vs DPR 2 outline landmarks and topology
 *  - interleaved bitmap nvgText() keeps working and reuses cached glyphs
 *  - nvgTextPath() itself creates/upload no textures and draws no triangles
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nanovg.h"

#define TPT_UPEM 2048.0f	/* Roboto-Regular and NotoEmoji-Regular unitsPerEm */

/* ----------------------------- recording backend ----------------------------- */

typedef struct { float x, y; } TPt;

typedef struct {
	int winding;			/* NVG_CCW / NVG_HOLE as declared on the NVGpath */
	int closed;
	int n;
	TPt* p;					/* copied path->fill contour points */
} TGeoPath;

typedef struct {
	int npaths;
	TGeoPath* paths;
	float bounds[4];
	int paintImage;
	float ir, ig, ib, ia;	/* fill paint inner color */
	float or_, og, ob, oa;	/* fill paint outer color */
	float fringe;
} TFillRec;

typedef struct {
	int n;
	TPt* p;					/* copied path->stroke ribbon vertices */
} TStrip;

typedef struct {
	float width;
	int npaths;
	TStrip* strips;
} TStrokeRec;

typedef struct {
	int w, h;
	unsigned char* pixels;
} TTexture;

typedef struct {
	int textures, updates, draws, tris, fills, strokes;
	TTexture tex[32];
	TFillRec fill;
	TStrokeRec stroke;
} Rec;

static int cbCreate(void* p) { (void)p; return 1; }

static int cbCreateTexture(void* p, int type, int w, int h, int flags, const unsigned char* data)
{
	Rec* r = (Rec*)p;
	int id = ++r->textures;
	(void)type; (void)flags;
	if (id >= 32) { printf("too many textures\n"); return 0; }
	r->tex[id].w = w; r->tex[id].h = h;
	r->tex[id].pixels = (unsigned char*)calloc((size_t)w * (size_t)h, 1);
	if (!r->tex[id].pixels) return 0;
	if (data) memcpy(r->tex[id].pixels, data, (size_t)w * (size_t)h);
	return id;
}

static int cbDeleteTexture(void* p, int id)
{
	Rec* r = (Rec*)p;
	if (id > 0 && id < 32) { free(r->tex[id].pixels); r->tex[id].pixels = NULL; }
	return 1;
}

static int cbUpdateTexture(void* p, int id, int x, int y, int w, int h, const unsigned char* data)
{
	Rec* r = (Rec*)p;
	TTexture* t;
	int j, i;
	r->updates++;
	if (id <= 0 || id >= 32 || !r->tex[id].pixels) return 1;
	t = &r->tex[id];
	for (j = y; j < y + h && j < t->h; ++j)
		for (i = x; i < x + w && i < t->w; ++i)
			t->pixels[j * t->w + i] = data[j * t->w + i];
	return 1;
}

static int cbGetTextureSize(void* p, int id, int* w, int* h)
{
	Rec* r = (Rec*)p;
	if (id > 0 && id < 32) { *w = r->tex[id].w; *h = r->tex[id].h; }
	else { *w = *h = 1; }
	return 1;
}

static void cbViewport(void* p, float w, float h, float d) { (void)p; if (!(w > 0 && h > 0 && d > 0)) abort(); }
static void cbNoop(void* p) { (void)p; }

static void freeFill(TFillRec* f)
{
	int i;
	for (i = 0; i < f->npaths; ++i) free(f->paths[i].p);
	free(f->paths);
	memset(f, 0, sizeof(*f));
}

static void freeStroke(TStrokeRec* s)
{
	int i;
	for (i = 0; i < s->npaths; ++i) free(s->strips[i].p);
	free(s->strips);
	memset(s, 0, sizeof(*s));
}

static void cbFill(void* p, NVGpaint* paint, NVGcompositeOperationState co, NVGscissor* sc,
				   float fringe, const float* b, const NVGpath* paths, int n)
{
	Rec* r = (Rec*)p;
	TFillRec* f = &r->fill;
	int i, k;
	(void)co; (void)sc;
	r->fills++;
	freeFill(f);
	f->fringe = fringe;
	if (b) memcpy(f->bounds, b, sizeof(float) * 4);
	if (paint) {
		f->paintImage = paint->image;
		f->ir = paint->innerColor.r; f->ig = paint->innerColor.g;
		f->ib = paint->innerColor.b; f->ia = paint->innerColor.a;
		f->or_ = paint->outerColor.r; f->og = paint->outerColor.g;
		f->ob = paint->outerColor.b; f->oa = paint->outerColor.a;
	}
	f->npaths = n;
	if (n > 0) {
		f->paths = (TGeoPath*)calloc((size_t)n, sizeof(TGeoPath));
		for (i = 0; i < n; ++i) {
			TGeoPath* g = &f->paths[i];
			g->winding = paths[i].winding;
			g->closed = paths[i].closed;
			g->n = paths[i].nfill;
			if (g->n > 0) {
				g->p = (TPt*)malloc((size_t)g->n * sizeof(TPt));
				for (k = 0; k < g->n; ++k) {
					g->p[k].x = paths[i].fill[k].x;
					g->p[k].y = paths[i].fill[k].y;
				}
			}
		}
	}
}

static void cbStroke(void* p, NVGpaint* paint, NVGcompositeOperationState co, NVGscissor* sc,
					 float fringe, float width, const NVGpath* paths, int n)
{
	Rec* r = (Rec*)p;
	TStrokeRec* s = &r->stroke;
	int i, k;
	(void)paint; (void)co; (void)sc; (void)fringe;
	r->strokes++;
	freeStroke(s);
	s->width = width;
	s->npaths = n;
	if (n > 0) {
		s->strips = (TStrip*)calloc((size_t)n, sizeof(TStrip));
		for (i = 0; i < n; ++i) {
			TStrip* st = &s->strips[i];
			st->n = paths[i].nstroke;
			if (st->n > 0) {
				st->p = (TPt*)malloc((size_t)st->n * sizeof(TPt));
				for (k = 0; k < st->n; ++k) {
					st->p[k].x = paths[i].stroke[k].x;
					st->p[k].y = paths[i].stroke[k].y;
				}
			}
		}
	}
}

static void cbTriangles(void* p, NVGpaint* paint, NVGcompositeOperationState co, NVGscissor* sc,
						const NVGvertex* v, int n, float fringe)
{
	Rec* r = (Rec*)p;
	int i;
	(void)co; (void)sc; (void)fringe;
	r->draws++;
	r->tris += n;
	if (paint->image <= 0) { printf("bitmap text triangles without image\n"); abort(); }
	if (n % 6 != 0) { printf("text verts not multiple of 6: %d\n", n); abort(); }
	for (i = 0; i < n; ++i) {
		if (!isfinite(v[i].x) || !isfinite(v[i].y)) abort();
		if (v[i].u < -1e-4f || v[i].u > 1.0001f || v[i].v < -1e-4f || v[i].v > 1.0001f) abort();
	}
}

static NVGcontext* makeCtx(Rec* r, int edgeAntiAlias)
{
	NVGparams p;
	NVGcontext* vg;
	memset(&p, 0, sizeof(p));
	p.userPtr = r;
	p.edgeAntiAlias = edgeAntiAlias;
	p.renderCreate = cbCreate;
	p.renderCreateTexture = cbCreateTexture;
	p.renderDeleteTexture = cbDeleteTexture;
	p.renderUpdateTexture = cbUpdateTexture;
	p.renderGetTextureSize = cbGetTextureSize;
	p.renderViewport = cbViewport;
	p.renderCancel = cbNoop;
	p.renderFlush = cbNoop;
	p.renderFill = cbFill;
	p.renderStroke = cbStroke;
	p.renderTriangles = cbTriangles;
	p.renderDelete = cbNoop;
	vg = nvgCreateInternal(&p);
	if (!vg) { printf("nvgCreateInternal failed\n"); exit(2); }
	return vg;
}

static int loadFonts(NVGcontext* vg, int withFallback)
{
	int font = nvgCreateFont(vg, "regular", "example/Roboto-Regular.ttf");
	if (font < 0) { printf("failed to load Roboto-Regular.ttf\n"); exit(2); }
	if (withFallback) {
		int emoji = nvgCreateFont(vg, "emoji", "example/NotoEmoji-Regular.ttf");
		if (emoji < 0) { printf("failed to load NotoEmoji-Regular.ttf\n"); exit(2); }
		if (!nvgAddFallbackFontId(vg, font, emoji)) { printf("add fallback failed\n"); exit(2); }
	}
	return font;
}

/* ----------------------------- geometry analysis ----------------------------- */

static float pathAreaSign(const TPt* p, int n)
{
	double a = 0.0;
	int i;
	for (i = 0; i < n; ++i) {
		int j = (i + 1) % n;
		a += (double)p[i].x * p[j].y - (double)p[i].y * p[j].x;
	}
	return (float)(a * 0.5);
}

/* Signed winding number of one recorded polyline (delivered point order). */
static int windingOf(const TGeoPath* g, float px, float py)
{
	int w = 0, i;
	for (i = 0; i < g->n; ++i) {
		const TPt* a = &g->p[i];
		const TPt* b = &g->p[(i + 1) % g->n];
		if (a->y <= py) {
			if (b->y > py) {
				float cross = (b->x - a->x) * (py - a->y) - (b->y - a->y) * (px - a->x);
				if (cross > 0.0f) w++;
			}
		} else {
			if (b->y <= py) {
				float cross = (b->x - a->x) * (py - a->y) - (b->y - a->y) * (px - a->x);
				if (cross < 0.0f) w--;
			}
		}
	}
	return w;
}

static int totalWinding(const TFillRec* f, float px, float py)
{
	int w = 0, i;
	for (i = 0; i < f->npaths; ++i)
		w += windingOf(&f->paths[i], px, py);
	return w;
}

static TPt fontPoint(float fx, float fy, float ox, float oy, float size)
{
	float k = size / TPT_UPEM;
	TPt r;
	r.x = ox + fx * k;
	r.y = oy - fy * k;
	return r;
}

static int totalFillVerts(const TFillRec* f)
{
	int n = 0, i;
	for (i = 0; i < f->npaths; ++i) n += f->paths[i].n;
	return n;
}

static float pathMinX(const TGeoPath* g) { float m = 1e30f; int i; for (i=0;i<g->n;i++) if (g->p[i].x<m) m=g->p[i].x; return m; }
static float pathMaxX(const TGeoPath* g) { float m = -1e30f; int i; for (i=0;i<g->n;i++) if (g->p[i].x>m) m=g->p[i].x; return m; }
static float pathMinY(const TGeoPath* g) { float m = 1e30f; int i; for (i=0;i<g->n;i++) if (g->p[i].y<m) m=g->p[i].y; return m; }

/* ----------------------------- test harness ----------------------------- */

static int g_fail = 0;
#define CHECK(cond, ...) do { \
	if (!(cond)) { \
		printf("CHECK FAIL (%s:%d): ", __FILE__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
		g_fail = 1; \
	} \
} while (0)

static void resetTextStyle(NVGcontext* vg, int font, float size)
{
	nvgResetTransform(vg);
	nvgFontFaceId(vg, font);
	nvgFontSize(vg, size);
	nvgFontBlur(vg, 0.0f);
	nvgTextLetterSpacing(vg, 0.0f);
	nvgTextLineHeight(vg, 1.0f);
	nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_BASELINE);
	nvgStrokeWidth(vg, 1.0f);
	nvgLineJoin(vg, NVG_MITER);
	nvgLineCap(vg, NVG_BUTT);
}

/* Begin a fresh path, append text outlines and fill (optionally stroke). */
static const TFillRec* outlineText(Rec* r, NVGcontext* vg, int font, float size,
								   const char* s, const char* end, float x, float y,
								   float strokeWidth)
{
	resetTextStyle(vg, font, size);
	nvgBeginPath(vg);
	nvgTextPath(vg, x, y, s, end);
	nvgFillColor(vg, nvgRGBA(210, 45, 45, 255));
	nvgFill(vg);
	if (strokeWidth > 0.0f) {
		nvgStrokeColor(vg, nvgRGBA(20, 20, 28, 255));
		nvgStrokeWidth(vg, strokeWidth);
		nvgStroke(vg);
	}
	return &r->fill;
}

/* Return-vs-nvgText parity in the current style; runs both at the same spot. */
static void checkAdvanceParity(NVGcontext* vg, const char* s, const char* end,
							   float x, float y, const char* label)
{
	float rt, rp, diff;
	nvgBeginPath(vg);
	rt = nvgText(vg, x, y, s, end);
	rp = nvgTextPath(vg, x, y, s, end);
	diff = fabsf(rt - rp);
	printf("[advance] %-14s nvgText=%.4f nvgTextPath=%.4f diff=%.5f\n", label, rt, rp, diff);
	CHECK(diff < 0.01f, "%s advance mismatch: nvgText=%.3f path=%.3f diff=%.4f", label, rt, rp, diff);
}

/* Check that a recorded point exists (within eps) among all fill vertices. */
static int hasPointNear(const TFillRec* f, float px, float py, float eps)
{
	int i, k;
	for (i = 0; i < f->npaths; ++i)
		for (k = 0; k < f->paths[i].n; ++k) {
			float dx = f->paths[i].p[k].x - px;
			float dy = f->paths[i].p[k].y - py;
			if (dx*dx + dy*dy < eps*eps) return 1;
		}
	return 0;
}

int main(void)
{
	Rec r1;
	Rec r2;
	Rec ra;
	NVGcontext* vg;
	NVGcontext* vgDpr;
	NVGcontext* vgNoFb;
	int font, fontDpr, fontNoFb;
	const TFillRec* f;
	int i;

	memset(&r1, 0, sizeof(r1));
	memset(&r2, 0, sizeof(r2));
	memset(&ra, 0, sizeof(ra));

	/* ===== Main geometry context: exact contour capture (edge AA off) ===== */
	vg = makeCtx(&r1, 0);
	font = loadFonts(vg, 1);
	nvgBeginFrame(vg, 1000, 820, 1.0f);
	resetTextStyle(vg, font, 40.0f);
	CHECK(r1.textures == 1, "initial font atlas texture count=%d", r1.textures);

	/* ---- advance parity against nvgText at identity / DPR=1 ---- */
	const char* boA = "BO\xC3\x81";			/* B O Á (Á = C3 81) */
	checkAdvanceParity(vg, "B", NULL, 60, 90, "B");
	checkAdvanceParity(vg, "O", NULL, 60, 90, "O");
	checkAdvanceParity(vg, "BO", NULL, 60, 90, "BO");
	checkAdvanceParity(vg, "B O", NULL, 60, 90, "B O");
	checkAdvanceParity(vg, "\xC3\x81", NULL, 60, 90, "A-acute");
	checkAdvanceParity(vg, "\xC3\xA9", NULL, 60, 90, "e-acute");
	checkAdvanceParity(vg, boA, boA + 2, 60, 90, "cut-BO");
	checkAdvanceParity(vg, boA, NULL, 60, 90, "BOAacute");
	checkAdvanceParity(vg, "\xF0\x9F\x98\x80", NULL, 60, 90, "emoji");

	/* ---- parity under non-default spacing / alignment rules ---- */
	{
		struct { float spacing; int align; const char* label; } styles[] = {
			{ 2.5f, NVG_ALIGN_LEFT  | NVG_ALIGN_BASELINE, "spacing2.5-left-base" },
			{ 0.0f, NVG_ALIGN_CENTER | NVG_ALIGN_BASELINE, "center-baseline" },
			{ 0.0f, NVG_ALIGN_RIGHT  | NVG_ALIGN_BASELINE, "right-baseline" },
			{ 1.0f, NVG_ALIGN_LEFT   | NVG_ALIGN_TOP,      "left-top" },
			{ 1.0f, NVG_ALIGN_LEFT   | NVG_ALIGN_MIDDLE,   "left-middle" },
			{ 1.0f, NVG_ALIGN_LEFT   | NVG_ALIGN_BOTTOM,   "left-bottom" },
			{ 3.0f, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE,   "spacing3-center-middle" },
		};
		unsigned k;
		for (k = 0; k < sizeof(styles) / sizeof(styles[0]); ++k) {
			float rt, rp, diff;
			nvgResetTransform(vg);
			nvgFontFaceId(vg, font);
			nvgFontSize(vg, 40.0f);
			nvgFontBlur(vg, 0.0f);
			nvgTextLetterSpacing(vg, styles[k].spacing);
			nvgTextAlign(vg, styles[k].align);
			nvgBeginPath(vg);
			rt = nvgText(vg, 400, 80, "BOÁ", NULL);
			rp = nvgTextPath(vg, 400, 80, "BOÁ", NULL);
			diff = fabsf(rt - rp);
			printf("[style] %-26s nvgText=%.4f nvgTextPath=%.4f diff=%.5f\n",
				   styles[k].label, rt, rp, diff);
			CHECK(diff < 0.01f, "style %s advance mismatch %.4f vs %.4f", styles[k].label, rt, rp);
		}
	}

	/* ---- B: outer + two holes, real curves, winding cancellation ---- */
	f = outlineText(&r1, vg, font, 40.0f, "B", NULL, 80, 170, 2.0f);
	{
		int nCCW = 0, nHole = 0, nv = totalFillVerts(f);
		TPt stem   = fontPoint(260, 700, 80, 170, 40);
		TPt upHo   = fontPoint(660, 1070, 80, 170, 40);
		TPt loHo   = fontPoint(690, 420, 80, 170, 40);
		TPt outside = fontPoint(-600, 700, 80, 170, 40);
		int wStem = totalWinding(f, stem.x, stem.y);
		int wUp = totalWinding(f, upHo.x, upHo.y);
		int wLo = totalWinding(f, loHo.x, loHo.y);
		int wOut = totalWinding(f, outside.x, outside.y);
		for (i = 0; i < f->npaths; ++i) {
			if (f->paths[i].winding == NVG_HOLE) nHole++;
			else nCCW++;
		}
		printf("[B] contours=%d CCW=%d HOLE=%d fillVerts=%d strokePaths=%d strokeVerts=%d\n",
			   f->npaths, nCCW, nHole, nv, r1.stroke.npaths,
			   (int)(r1.stroke.npaths ? (r1.stroke.strips[0].n) : 0));
		printf("[B] areas: outer=%.1f hole1=%.1f hole2=%.1f\n",
			   f->npaths > 0 ? pathAreaSign(f->paths[0].p, f->paths[0].n) : 0,
			   f->npaths > 1 ? pathAreaSign(f->paths[1].p, f->paths[1].n) : 0,
			   f->npaths > 2 ? pathAreaSign(f->paths[2].p, f->paths[2].n) : 0);
		printf("[B] winding samples: stem(%.*f,%.*f)=%d upperHole=%d lowerHole=%d outside=%d\n",
			   2, stem.x, 2, stem.y, wStem, wUp, wLo, wOut);
		CHECK(f->npaths == 3, "B should produce 3 contours, got %d", f->npaths);
		CHECK(nCCW == 1 && nHole == 2, "B windings CCW=%d HOLE=%d", nCCW, nHole);
		CHECK(nv > 40, "B curve subdivision produced too few fill verts: %d", nv);
		CHECK(abs(wStem) == 1, "B stem winding=%d (want +/-1)", wStem);
		CHECK(wUp == 0, "B upper counter winding=%d (want 0)", wUp);
		CHECK(wLo == 0, "B lower counter winding=%d (want 0)", wLo);
		CHECK(wOut == 0, "B outside winding=%d (want 0)", wOut);
		CHECK(r1.stroke.npaths == 3 && r1.stroke.width > 1.9f, "B stroke geometry missing");
	}

	/* ---- O: outer + one hole ---- */
	f = outlineText(&r1, vg, font, 40.0f, "O", NULL, 80, 300, 2.0f);
	{
		TPt ring = fontPoint(200, 700, 80, 300, 40);
		TPt hole = fontPoint(697, 727, 80, 300, 40);
		int wRing = totalWinding(f, ring.x, ring.y);
		int wHole = totalWinding(f, hole.x, hole.y);
		int nHole = 0;
		for (i = 0; i < f->npaths; ++i) if (f->paths[i].winding == NVG_HOLE) nHole++;
		printf("[O] contours=%d HOLE=%d fillVerts=%d ringW=%d holeW=%d bounds=(%.1f,%.1f,%.1f,%.1f)\n",
			   f->npaths, nHole, totalFillVerts(f), wRing, wHole,
			   f->bounds[0], f->bounds[1], f->bounds[2], f->bounds[3]);
		CHECK(f->npaths == 2 && nHole == 1, "O contours=%d holes=%d", f->npaths, nHole);
		CHECK(abs(wRing) == 1, "O ring winding=%d", wRing);
		CHECK(wHole == 0, "O counter winding=%d", wHole);
		/* known Roboto O landmarks at size 40: outer left x=113/2048*40 */
		CHECK(hasPointNear(f, 80 + 113.0f * 40.0f / TPT_UPEM, 300 - 598.0f * 40.0f / TPT_UPEM, 0.6f),
			  "O landmark missing");
	}

	/* ---- A-acute: A outer + A counter + separate acute accent ---- */
	f = outlineText(&r1, vg, font, 40.0f, "\xC3\x81", NULL, 80, 430, 0.0f);
	{
		int nHole = 0;
		float accentMinY, aOuterMinY;
		TPt accent = fontPoint(820, 1700, 80, 430, 40);
		int wAccent = totalWinding(f, accent.x, accent.y);
		for (i = 0; i < f->npaths; ++i) if (f->paths[i].winding == NVG_HOLE) nHole++;
		accentMinY = f->npaths > 2 ? pathMinY(&f->paths[2]) : 0;
		aOuterMinY = f->npaths > 0 ? pathMinY(&f->paths[0]) : 0;
		printf("[A-acute] contours=%d HOLE=%d accentMinY=%.2f AouterMinY=%.2f accentSampleW=%d\n",
			   f->npaths, nHole, accentMinY, aOuterMinY, wAccent);
		CHECK(f->npaths == 3, "A-acute should have 3 contours, got %d", f->npaths);
		CHECK(nHole == 1, "A-acute only the A counter is a hole, got %d", nHole);
		CHECK(accentMinY < aOuterMinY - 3.0f, "acute accent not above A body");
		CHECK(abs(wAccent) == 1, "separate accent should be solid, winding=%d", wAccent);
	}

	/* ---- space advances but emits no contour; position after space ---- */
	f = outlineText(&r1, vg, font, 40.0f, "B O", NULL, 80, 560, 0.0f);
	{
		float bMaxX = pathMaxX(&f->paths[0]);
		float oMinX = pathMinX(&f->paths[3]);
		printf("[space] 'B O' contours=%d (expect 5) BmaxX=%.2f OminX=%.2f gap=%.2f\n",
			   f->npaths, bMaxX, oMinX, oMinX - bMaxX);
		CHECK(f->npaths == 5, "'B O' should have 5 glyph contours, got %d", f->npaths);
		CHECK(oMinX > bMaxX + 8.0f, "space gap too small: %.2f", oMinX - bMaxX);
		/* True metric expectation: B adv 1309 + space adv 509 units at size 40. */
		{
			float expectedOOrigin = 80.0f + (1309.0f + 509.0f) * 40.0f / TPT_UPEM;
			float expectedOMin = expectedOOrigin + 113.0f * 40.0f / TPT_UPEM;
			printf("[space] metric Omin expected~%.2f recorded=%.2f\n", expectedOMin, oMinX);
			CHECK(fabsf(oMinX - expectedOMin) < 1.2f, "O position after space off: %.2f vs %.2f", oMinX, expectedOMin);
		}
	}
	f = outlineText(&r1, vg, font, 40.0f, "   ", NULL, 80, 640, 0.0f);
	CHECK(f->npaths == 0, "spaces must produce no contours, got %d", f->npaths);
	printf("[space] spaces-only path contours=%d fills=%d (no outline appended)\n", f->npaths, r1.fills);

	/* ---- UTF-8 cutoff via end ---- */
	{
		const char* s = "BO\xC3\x81";			/* B O Á(2 bytes) */
		const char* endBO = s + 2;				/* after 'O' */
		f = outlineText(&r1, vg, font, 40.0f, s, endBO, 80, 700, 0.0f);
		printf("[cutoff] end after 'BO': contours=%d (expect 5)\n", f->npaths);
		CHECK(f->npaths == 5, "end cutoff should process only BO, got %d", f->npaths);
		f = outlineText(&r1, vg, font, 40.0f, s, NULL, 80, 760, 0.0f);
		printf("[cutoff] full 'BOÁ': contours=%d (expect 8 = B3+O2+Á3)\n", f->npaths);
		CHECK(f->npaths == 8, "full BOAacute should have 8 contours, got %d", f->npaths);
	}

	/* ---- fallback emoji U+1F600 from NotoEmoji ---- */
	f = outlineText(&r1, vg, font, 64.0f, "\xF0\x9F\x98\x80", NULL, 520, 180, 0.0f);
	{
		int nHole = 0;
		for (i = 0; i < f->npaths; ++i) if (f->paths[i].winding == NVG_HOLE) nHole++;
		printf("[emoji-fallback] U+1F600 contours=%d HOLE=%d fillVerts=%d bounds=(%.1f,%.1f,%.1f,%.1f)\n",
			   f->npaths, nHole, totalFillVerts(f), f->bounds[0], f->bounds[1], f->bounds[2], f->bounds[3]);
		CHECK(f->npaths == 9, "NotoEmoji U+1F600 should supply 9 contours, got %d", f->npaths);
		CHECK(nHole >= 7, "emoji counters should be flagged holes, got %d", nHole);
		CHECK(totalFillVerts(f) >= 110, "emoji curves not subdivided enough: %d", totalFillVerts(f));
		CHECK(f->bounds[2] - f->bounds[0] > 40.0f, "emoji width unexpected %.1f", f->bounds[2] - f->bounds[0]);
	}

	/* ---- context without fallback: emoji must yield no outline ---- */
	vgNoFb = makeCtx(&r2, 0);
	fontNoFb = loadFonts(vgNoFb, 0);
	nvgBeginFrame(vgNoFb, 400, 300, 1.0f);
	f = outlineText(&r2, vgNoFb, fontNoFb, 64.0f, "\xF0\x9F\x98\x80", NULL, 40, 120, 0.0f);
	printf("[fallback-control] Roboto-only U+1F600 contours=%d (expect 0)\n", f->npaths);
	CHECK(f->npaths == 0, "without fallback the missing codepoint must append nothing");
	nvgEndFrame(vgNoFb);
	nvgDeleteInternal(vgNoFb);

	/* ===== composite existing sub-path + two appends + transforms ===== */
	/* non-uniform scale: user rect first, then B and O appended twice */
	resetTextStyle(vg, font, 40.0f);
	nvgSave(vg);
	nvgTranslate(vg, 150, 690);
	nvgScale(vg, 2.0f, 0.5f);
	nvgBeginPath(vg);
	nvgRect(vg, -40, -12, 46, 34);			/* pre-existing sub-path must survive */
	nvgTextPath(vg, 0, 52, "B", NULL);		/* first append */
	nvgTextPath(vg, 130, 52, "O", NULL);	/* second append */
	nvgFillColor(vg, nvgRGBA(40, 90, 220, 255));
	nvgFill(vg);
	nvgStrokeColor(vg, nvgRGBA(10, 10, 10, 255));
	nvgStrokeWidth(vg, 1.5f);
	nvgStroke(vg);
	{
		float m[6];
		TPt hoLocal = fontPoint(660, 1070, 0, 52, 40);
		TPt stemLocal = fontPoint(260, 700, 0, 52, 40);
		float qx, qy, sx, sy;
		nvgCurrentTransform(vg, m);
		nvgTransformPoint(&qx, &qy, m, hoLocal.x, hoLocal.y);
		nvgTransformPoint(&sx, &sy, m, stemLocal.x, stemLocal.y);
		f = &r1.fill;
		{
			int sv = 0, si;
			for (si = 0; si < r1.stroke.npaths; ++si) sv += r1.stroke.strips[si].n;
			printf("[transform-scale] paths=%d (expect 6=rect+3B+2O) holeW=%d stemW=%d strokeVerts=%d\n",
				   f->npaths, totalWinding(f, qx, qy), totalWinding(f, sx, sy), sv);
		}
		CHECK(f->npaths == 6, "composite+2 appends path count=%d want 6", f->npaths);
		CHECK(totalWinding(f, qx, qy) == 0, "scaled B counter winding=%d", totalWinding(f, qx, qy));
		CHECK(abs(totalWinding(f, sx, sy)) == 1, "scaled B stem winding");
		/* the original user rect corners must still be present in recorded geometry */
		{
			float corners[4][2] = {{-40,-12},{6,-12},{6,22},{-40,22}};
			int ok = 1, k;
			for (k = 0; k < 4; ++k) {
				float cx, cy;
				nvgTransformPoint(&cx, &cy, m, corners[k][0], corners[k][1]);
				if (!hasPointNear(f, cx, cy, 0.05f)) ok = 0;
			}
			CHECK(ok, "pre-existing rect sub-path geometry lost under transform");
		}
	}
	nvgRestore(vg);

	/* skew + O hole */
	resetTextStyle(vg, font, 40.0f);
	nvgSave(vg);
	nvgTranslate(vg, 560, 700);
	nvgSkewX(vg, 0.35f);
	nvgBeginPath(vg);
	nvgTextPath(vg, 0, 44, "O", NULL);
	nvgFillColor(vg, nvgRGBA(30, 160, 90, 255));
	nvgFill(vg);
	{
		float m[6];
		TPt holeLocal = fontPoint(697, 727, 0, 44, 40);
		float qx, qy;
		nvgCurrentTransform(vg, m);
		nvgTransformPoint(&qx, &qy, m, holeLocal.x, holeLocal.y);
		f = &r1.fill;
		printf("[transform-skew] paths=%d O-hole transformed winding=%d det=%.3f\n",
			   f->npaths, totalWinding(f, qx, qy), m[0]*m[3] - m[2]*m[1]);
		CHECK(f->npaths == 2, "skewed O contours=%d", f->npaths);
		CHECK(totalWinding(f, qx, qy) == 0, "skewed O counter winding=%d", totalWinding(f, qx, qy));
	}
	nvgRestore(vg);

	/* reflection (negative determinant) + B */
	resetTextStyle(vg, font, 40.0f);
	nvgSave(vg);
	nvgTransform(vg, -1.0f, 0.0f, 0.0f, 1.0f, 760.0f, 150.0f);
	nvgBeginPath(vg);
	nvgTextPath(vg, 60, 120, "B", NULL);
	nvgFillColor(vg, nvgRGBA(150, 60, 200, 255));
	nvgFill(vg);
	{
		float m[6];
		TPt hoLocal = fontPoint(660, 1070, 60, 120, 40);
		TPt stemLocal = fontPoint(260, 700, 60, 120, 40);
		float qx, qy, sx, sy;
		float det;
		nvgCurrentTransform(vg, m);
		det = m[0]*m[3] - m[2]*m[1];
		nvgTransformPoint(&qx, &qy, m, hoLocal.x, hoLocal.y);
		nvgTransformPoint(&sx, &sy, m, stemLocal.x, stemLocal.y);
		f = &r1.fill;
		printf("[transform-reflect] det=%.3f paths=%d reflected B hole winding=%d stem winding=%d\n",
			   det, f->npaths, totalWinding(f, qx, qy), totalWinding(f, sx, sy));
		CHECK(det < 0.0f, "reflection matrix determinant should be negative");
		CHECK(f->npaths == 3, "reflected B contours=%d", f->npaths);
		CHECK(totalWinding(f, qx, qy) == 0, "reflected B counter winding=%d", totalWinding(f, qx, qy));
		CHECK(abs(totalWinding(f, sx, sy)) == 1, "reflected B stem winding=%d", totalWinding(f, sx, sy));
	}
	nvgRestore(vg);

	nvgEndFrame(vg);
	nvgDeleteInternal(vg);

	/* ===== DPR=2 context: outline landmarks must not be pixel snapped ===== */
	vgDpr = makeCtx(&r2, 0);
	fontDpr = loadFonts(vgDpr, 1);
	nvgBeginFrame(vgDpr, 1000, 500, 2.0f);
	f = outlineText(&r2, vgDpr, fontDpr, 40.0f, "B", NULL, 80, 140, 0.0f);
	{
		/* Roboto B move start M(180,0) maps to (80+180*k, 140). */
		float lx = 80.0f + 180.0f * 40.0f / TPT_UPEM;
		float ly = 140.0f;
		TPt ho = fontPoint(660, 1070, 80, 140, 40);
		printf("[dpr2] B contours=%d fillVerts=%d landmark(%.3f,%.1f)present=%d holeW=%d\n",
			   f->npaths, totalFillVerts(f), lx, ly, hasPointNear(f, lx, ly, 0.02f),
			   totalWinding(f, ho.x, ho.y));
		CHECK(f->npaths == 3, "dpr2 B contours=%d", f->npaths);
		CHECK(hasPointNear(f, lx, ly, 0.02f), "dpr2 outline landmark snapped/changed");
		CHECK(totalWinding(f, ho.x, ho.y) == 0, "dpr2 B hole winding=%d", totalWinding(f, ho.x, ho.y));
	}
	nvgEndFrame(vgDpr);
	nvgDeleteInternal(vgDpr);

	/* ===== AA backend + interleaved bitmap text + texture events ===== */
	vg = makeCtx(&ra, 1);
	font = loadFonts(vg, 1);
	nvgBeginFrame(vg, 1000, 620, 1.0f);
	resetTextStyle(vg, font, 40.0f);
	{
		int tex0 = ra.textures, upd0 = ra.updates, draw0 = ra.draws;
		int fill0 = ra.fills, stroke0 = ra.strokes;
		NVGpaint grad;
		float tx1, tx2;

		/* vector text with gradient fill, then real stroke along outlines */
		nvgBeginPath(vg);
		nvgTextPath(vg, 60, 110, "BO", NULL);
		CHECK(ra.textures == tex0 && ra.updates == upd0 && ra.draws == draw0,
			  "nvgTextPath emitted render/texture events: tex %d->%d upd %d->%d draws %d->%d",
			  tex0, ra.textures, upd0, ra.updates, draw0, ra.draws);
		grad = nvgLinearGradient(vg, 60, 70, 60, 120,
								 nvgRGBA(255, 40, 40, 255), nvgRGBA(30, 60, 255, 255));
		nvgFillPaint(vg, grad);
		nvgFill(vg);
		nvgStrokeColor(vg, nvgRGBA(0, 0, 0, 255));
		nvgStrokeWidth(vg, 2.5f);
		nvgStroke(vg);
		CHECK(ra.fills == fill0 + 1 && ra.strokes == stroke0 + 1, "gradient fill/stroke callbacks");
		CHECK(ra.fill.paintImage == 0, "gradient fill must not use an image");
		CHECK(ra.fill.ir > 0.9f && ra.fill.ib < 0.2f, "gradient start color not recorded: %.2f %.2f %.2f",
			  ra.fill.ir, ra.fill.ig, ra.fill.ib);
		CHECK(ra.fill.ob > 0.9f && ra.fill.or_ < 0.2f, "gradient end color not recorded: %.2f %.2f %.2f",
			  ra.fill.or_, ra.fill.og, ra.fill.ob);
		printf("[interleave] gradient vector BO: fill=1 stroke=1 fillPaths=%d fillVerts=%d strokeVerts=%d\n",
			   ra.fill.npaths, totalFillVerts(&ra.fill),
			   ra.stroke.npaths ? (int)(ra.stroke.strips[0].n + ra.stroke.strips[1].n) : 0);

		/* bitmap nvgText after vector path: uploads glyph atlas + triangles */
		tx1 = nvgText(vg, 60, 210, "BO", NULL);
		CHECK(ra.draws == draw0 + 1, "bitmap text did not emit triangles draw");
		CHECK(ra.tris >= 12, "bitmap text triangles=%d", ra.tris);
		CHECK(ra.updates >= upd0 + 1, "first bitmap BO did not upload glyph atlas");
		{
			int updAfterFirst = ra.updates;
			int trisAfterFirst = ra.tris;
			/* repeated bitmap text reuses cached glyphs: no new upload */
			tx2 = nvgText(vg, 60, 270, "BO", NULL);
			CHECK(ra.updates == updAfterFirst, "cached glyphs triggered re-upload: %d -> %d",
				  updAfterFirst, ra.updates);
			CHECK(ra.tris == trisAfterFirst + 12, "second bitmap BO triangle count=%d", ra.tris - trisAfterFirst);
			CHECK(fabsf(tx1 - tx2) < 0.01f, "bitmap BO advance inconsistent %.3f vs %.3f", tx1, tx2);
			printf("[interleave] bitmap BO advances=%.3f/%.3f atlasUpdates=%d totalTriVerts=%d (cache reused)\n",
				   tx1, tx2, ra.updates, ra.tris);
		}

		/* one path: append B, interleave bitmap X (immediate draw), append O */
		{
			int drawsBefore = ra.draws;
			nvgBeginPath(vg);
			nvgTextPath(vg, 60, 360, "B", NULL);
			nvgText(vg, 60, 470, "X", NULL);
			CHECK(ra.draws == drawsBefore + 1, "interleaved bitmap X draw missing");
			nvgTextPath(vg, 60, 360, "O", NULL);
			nvgFillColor(vg, nvgRGBA(255, 255, 255, 255));
			nvgFill(vg);
			CHECK(ra.fill.npaths == 5, "interleaved same-path B+O contours=%d want 5", ra.fill.npaths);
			printf("[interleave] same path B + bitmap X + O -> fill paths=%d (bitmap draws=%d)\n",
				   ra.fill.npaths, ra.draws - draw0);
		}

		/* nvgTextPath for the fallback emoji on the AA backend also stays texture-free */
		{
			int texBefore = ra.textures, updBefore = ra.updates, drawBefore = ra.draws;
			nvgBeginPath(vg);
			nvgTextPath(vg, 520, 210, "\xF0\x9F\x98\x80", NULL);
			CHECK(ra.textures == texBefore && ra.updates == updBefore && ra.draws == drawBefore,
				  "emoji nvgTextPath caused texture/draw events");
			nvgFillColor(vg, nvgRGBA(255, 200, 0, 255));
			nvgFill(vg);
			CHECK(ra.fill.npaths == 9, "AA emoji contours=%d want 9", ra.fill.npaths);
		}

		/* fontBlur must be ignored by nvgTextPath but not break parity */
		{
			float pb0, pb8;
			nvgFontBlur(vg, 0.0f);
			nvgBeginPath(vg);
			pb0 = nvgTextPath(vg, 60, 540, "B", NULL);
			nvgFill(vg);
			CHECK(ra.fill.npaths == 3, "blur0 B contours=%d", ra.fill.npaths);
			nvgFontBlur(vg, 8.0f);
			nvgBeginPath(vg);
			pb8 = nvgTextPath(vg, 60, 540, "B", NULL);
			nvgFill(vg);
			CHECK(ra.fill.npaths == 3, "blur8 B contours=%d", ra.fill.npaths);
			CHECK(fabsf(pb0 - pb8) < 1e-6f, "fontBlur changed nvgTextPath advance %.4f vs %.4f", pb0, pb8);
			nvgFontBlur(vg, 0.0f);
			printf("[state] fontBlur ignored: advance blur0=%.4f blur8=%.4f contours stable\n", pb0, pb8);
		}

		printf("[events] texturesCreated=%d atlasUpdates=%d triangleDraws=%d triangleVerts=%d fills=%d strokes=%d\n",
			   ra.textures, ra.updates, ra.draws, ra.tris, ra.fills, ra.strokes);
	}
	nvgEndFrame(vg);
	nvgDeleteInternal(vg);

	if (g_fail) {
		printf("TEXT_PATH_TEST_FAILED (%d check group failures)\n", g_fail);
		return 1;
	}
	puts("TEXT_PATH_TEST_OK: vector glyph outlines, holes, spacing, cutoff, fallback,");
	puts("transforms/DPR, interleaved bitmap text and texture events all verified");
	return 0;
}
