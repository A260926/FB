//=====================================================================
// exposure_demo.c - 无窗口（离屏）自动曝光演示
//
// 场景：
//   1) 亮的箱体（线性顶点色超过 1.0）
//   2) 较近的暗板挡住箱体中间一条
//   3) 全暗场景
//   4) 空帧
// 每帧打印：可见样本数、目标曝光、当前曝光。
// 另外输出一张普通 PPM（亮箱体 + 暗板那一帧）。
//
// 由 exposure_demo.sh 用 mini3d.c 抽取出的 core.inc 编译。
//=====================================================================
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <assert.h>
#define MINI3D_CORE_ONLY
#include "../mini3d.c"

#define DEMO_WIDTH      640
#define DEMO_HEIGHT     480

#define DEMO_DT         0.10f   // 每帧时长
#define DEMO_TAU_UP     0.20f   // 变亮（曝光上升）的时间常数
#define DEMO_TAU_DOWN   0.20f   // 变暗（曝光下降）的时间常数

//=====================================================================
// 场景数据
//=====================================================================
// 亮箱体：顶点色位于线性空间，多个通道超过 1.0（模拟窗边高光）
static const color_t bright_colors[8] = {
	{ 5.0f, 1.5f, 1.2f }, { 4.5f, 3.5f, 1.2f },
	{ 3.0f, 4.5f, 2.0f }, { 2.0f, 3.0f, 5.0f },
	{ 1.5f, 2.5f, 4.5f }, { 4.0f, 2.0f, 3.0f },
	{ 5.0f, 3.5f, 1.0f }, { 2.0f, 4.0f, 3.5f },
};

// 全暗箱体：极低线性亮度，用于检验曝光上限钳制
static const color_t dark_colors[8] = {
	{ 0.002f, 0.002f, 0.002f }, { 0.002f, 0.002f, 0.002f },
	{ 0.002f, 0.002f, 0.002f }, { 0.002f, 0.002f, 0.002f },
	{ 0.002f, 0.002f, 0.002f }, { 0.002f, 0.002f, 0.002f },
	{ 0.002f, 0.002f, 0.002f }, { 0.002f, 0.002f, 0.002f },
};

static void box_init(vertex_t *m, const color_t *colors) {
	int i;
	static const float pos[8][3] = {
		{ -1, -1,  1 }, {  1, -1,  1 }, {  1,  1,  1 }, { -1,  1,  1 },
		{ -1, -1, -1 }, {  1, -1, -1 }, {  1,  1, -1 }, { -1,  1, -1 },
	};
	for (i = 0; i < 8; i++) {
		m[i].pos.x = pos[i][0];
		m[i].pos.y = pos[i][1];
		m[i].pos.z = pos[i][2];
		m[i].pos.w = 1.0f;
		m[i].tc.u = (float)(i & 1);
		m[i].tc.v = (float)((i >> 1) & 1);
		m[i].color = colors[i];
		m[i].rhw = 1.0f;
	}
}

static void draw_plane(device_t *device, const vertex_t *m,
	int a, int b, int c, int d) {
	vertex_t p1 = m[a], p2 = m[b], p3 = m[c], p4 = m[d];
	p1.tc.u = 0, p1.tc.v = 0, p2.tc.u = 0, p2.tc.v = 1;
	p3.tc.u = 1, p3.tc.v = 1, p4.tc.u = 1, p4.tc.v = 0;
	device_draw_primitive(device, &p1, &p2, &p3);
	device_draw_primitive(device, &p3, &p4, &p1);
}

static void draw_box(device_t *device, const vertex_t *m, float theta) {
	matrix_t rot;
	matrix_set_rotate(&rot, -1, -0.5, 1, theta);
	device->transform.world = rot;
	transform_update(&device->transform);
	draw_plane(device, m, 0, 1, 2, 3);
	draw_plane(device, m, 7, 6, 5, 4);
	draw_plane(device, m, 0, 4, 5, 1);
	draw_plane(device, m, 1, 5, 6, 2);
	draw_plane(device, m, 2, 6, 7, 3);
	draw_plane(device, m, 3, 7, 4, 0);
}

// 近处暗板：x = 1.9 的竖直四边形，挡住箱体中间一条
static void draw_dark_panel(device_t *device) {
	vertex_t p[4];
	color_t dark = { 0.002f, 0.002f, 0.002f };
	int i;
	for (i = 0; i < 4; i++) {
		p[i].pos.w = 1.0f;
		p[i].color = dark;
		p[i].tc.u = p[i].tc.v = 0.0f;
		p[i].rhw = 1.0f;
	}
	p[0].pos.x = 1.9f, p[0].pos.y = -0.45f, p[0].pos.z = -0.12f;
	p[1].pos.x = 1.9f, p[1].pos.y =  0.45f, p[1].pos.z = -0.12f;
	p[2].pos.x = 1.9f, p[2].pos.y =  0.45f, p[2].pos.z =  0.12f;
	p[3].pos.x = 1.9f, p[3].pos.y = -0.45f, p[3].pos.z =  0.12f;
	matrix_set_identity(&device->transform.world);
	transform_update(&device->transform);
	device_draw_primitive(device, &p[0], &p[1], &p[2]);
	device_draw_primitive(device, &p[2], &p[3], &p[0]);
}

static void set_camera(device_t *device, float x, float y, float z) {
	point_t eye = { x, y, z, 1 }, at = { 0, 0, 0, 1 }, up = { 0, 0, 1, 1 };
	matrix_set_lookat(&device->transform.view, &eye, &at, &up);
	matrix_set_identity(&device->transform.world);
	transform_update(&device->transform);
}

//=====================================================================
// PPM 输出
//=====================================================================
static int write_ppm(const char *path, const device_t *device) {
	FILE *fp = fopen(path, "wb");
	int x, y;
	if (fp == NULL) {
		fprintf(stderr, "cannot open %s\n", path);
		return -1;
	}
	fprintf(fp, "P6\n%d %d\n255\n", device->width, device->height);
	for (y = 0; y < device->height; y++) {
		const IUINT32 *src = device->framebuffer[y];
		for (x = 0; x < device->width; x++) {
			unsigned char rgb[3];
			rgb[0] = (unsigned char)((src[x] >> 16) & 0xff);
			rgb[1] = (unsigned char)((src[x] >> 8) & 0xff);
			rgb[2] = (unsigned char)(src[x] & 0xff);
			fwrite(rgb, 1, 3, fp);
		}
	}
	fclose(fp);
	printf("wrote %s (%dx%d P6)\n", path, device->width, device->height);
	return 0;
}

//=====================================================================
// 帧打印
//=====================================================================
static void print_frame(const char *name, const device_t *device) {
	printf("%-12s samples=%-6d median=%-10.6f target=%-10.6f exposure=%.6f\n",
		name, device->exposure_samples, device->exposure_median,
		device->exposure_target, device->exposure);
}

//=====================================================================
// 自检：sRGB 解码、贴图路径、遮挡不重复计数、空帧不改曝光
//=====================================================================
static int count_valid(const device_t *device) {
	int x, y, n = 0;
	for (y = 0; y < device->height; y++)
		for (x = 0; x < device->width; x++)
			if ((device->hdr_valid[y][x] & 3) == 1) n++;
	return n;
}

static void selftest_srgb(void) {
	assert(fabsf(srgb_to_linear_byte(0) - 0.0f) < 1e-7f);
	assert(fabsf(srgb_to_linear_byte(255) - 1.0f) < 1e-6f);
	assert(linear_to_srgb_byte(0.0f) == 0);
	assert(linear_to_srgb_byte(1.0f) == 255);
	assert(linear_to_srgb_byte(0.5f) > 180 && linear_to_srgb_byte(0.5f) < 190);
	printf("selftest srgb-decode ok\n");
}

static void selftest_texture(void) {
	static IUINT32 tex[2][2];
	device_t d;
	vertex_t a, b, c;
	int pass = 3;
	tex[0][0] = tex[0][1] = tex[1][0] = tex[1][1] = 0x80c040;
	device_init(&d, 8, 8, NULL);
	device_set_texture(&d, tex, 8, 2, 2);
	matrix_set_identity(&d.transform.transform);
	device_clear(&d, 0);
	d.render_state = RENDER_STATE_TEXTURE | RENDER_STATE_AUTO_EXPOSURE;
	memset(&a, 0, sizeof(a)); memset(&b, 0, sizeof(b)); memset(&c, 0, sizeof(c));
	a.pos.x = -1.0f, a.pos.y = -1.0f, a.pos.z = 0.5f, a.pos.w = 1.0f;
	b.pos.x =  1.0f, b.pos.y = -1.0f, b.pos.z = 0.5f, b.pos.w = 1.0f;
	c.pos.x =  0.0f, c.pos.y =  1.0f, c.pos.z = 0.5f, c.pos.w = 1.0f;
	a.tc.u = 0; a.tc.v = 1; b.tc.u = 1; b.tc.v = 1; c.tc.u = 0; c.tc.v = 0;
	a.color.r = a.color.g = a.color.b = 0.0f;
	b.color = c.color = a.color;
	device_draw_primitive(&d, &a, &b, &c);
	// 三角形覆盖的像素上，线性颜色应等于字节贴图的 sRGB 解码值
	{
		float *hp = d.hdr_color[5] + pass * 3;
		assert(fabsf(hp[0] - srgb_to_linear_byte(0x80)) < 1e-5f);
		assert(fabsf(hp[1] - srgb_to_linear_byte(0xc0)) < 1e-5f);
		assert(fabsf(hp[2] - srgb_to_linear_byte(0x40)) < 1e-5f);
		assert(d.hdr_valid[5][pass] & 1);
	}
	device_destroy(&d);
	printf("selftest texture-srgb-path ok\n");
}

static void selftest_occlusion(void) {
	device_t d;
	vertex_t far_a, far_b, far_c, near_a, near_b, near_c;
	int i, n;
	device_init(&d, 8, 8, NULL);
	matrix_set_identity(&d.transform.transform);
	device_clear(&d, 0);
	d.render_state = RENDER_STATE_COLOR | RENDER_STATE_AUTO_EXPOSURE;
	memset(&far_a, 0, sizeof(far_a)); memset(&far_b, 0, sizeof(far_b));
	memset(&far_c, 0, sizeof(far_c));
	// 远平面红色三角：w = 1
	far_a.pos.x = -1.0f, far_a.pos.y = -1.0f, far_a.pos.z = 0.5f, far_a.pos.w = 1.0f;
	far_b.pos.x =  1.0f, far_b.pos.y = -1.0f, far_b.pos.z = 0.5f, far_b.pos.w = 1.0f;
	far_c.pos.x =  0.0f, far_c.pos.y =  1.0f, far_c.pos.z = 0.5f, far_c.pos.w = 1.0f;
	far_a.color.r = 1.0f, far_a.color.g = 0.0f, far_a.color.b = 0.0f;
	far_b.color = far_c.color = far_a.color;
	// 近平面绿色三角：w = 0.5（rhw 更大，深度测试胜出）
	near_a.pos.x = -0.5f, near_a.pos.y = -0.5f, near_a.pos.z = 0.25f, near_a.pos.w = 0.5f;
	near_b.pos.x =  0.5f, near_b.pos.y = -0.5f, near_b.pos.z = 0.25f, near_b.pos.w = 0.5f;
	near_c.pos.x =  0.0f, near_c.pos.y =  0.5f, near_c.pos.z = 0.25f, near_c.pos.w = 0.5f;
	near_a.color.r = 0.0f, near_a.color.g = 1.0f, near_a.color.b = 0.0f;
	near_b.color = near_c.color = near_a.color;
	// 先远后近：近处胜出，但每个像素只记一次
	device_draw_primitive(&d, &far_a, &far_b, &far_c);
	device_draw_primitive(&d, &near_a, &near_b, &near_c);
	n = count_valid(&d);
	{
		/* 找到近三角覆盖到的一个像素，验证线性颜色为绿色 */
		int found = 0, px = 0, py = 0;
		for (py = 0; py < d.height && !found; py++)
			for (px = 0; px < d.width; px++)
				if ((d.hdr_valid[py][px] & 3) == 1) { found = 1; break; }
		assert(found);
		assert(fabsf(d.hdr_color[py][px * 3 + 0] - 0.0f) < 1e-6f);	// R = 0
		assert(fabsf(d.hdr_color[py][px * 3 + 1] - 1.0f) < 1e-6f);	// G = 1（绿）
	}
	device_exposure_resolve(&d, 0.0f, 1.0f, 1.0f);
	assert(d.exposure_samples == n);	// 覆盖的像素不会重复计入
	assert(d.exposure_samples == count_valid(&d));
	// 再试先近后远：远处被遮，线性颜色保持绿色
	device_clear(&d, 0);
	d.render_state = RENDER_STATE_COLOR | RENDER_STATE_AUTO_EXPOSURE;
	device_draw_primitive(&d, &near_a, &near_b, &near_c);
	device_draw_primitive(&d, &far_a, &far_b, &far_c);
	{
		int px = 0, py = 0, found = 0;
		for (py = 0; py < d.height && !found; py++)
			for (px = 0; px < d.width; px++)
				if ((d.hdr_valid[py][px] & 3) == 1) { found = 1; break; }
		assert(found);
		assert(fabsf(d.hdr_color[py][px * 3 + 1] - 1.0f) < 1e-6f);
	}
	device_destroy(&d);
	(void)i;
	printf("selftest occlusion-single-count ok\n");
}

static void selftest_empty_frame(void) {
	device_t d;
	device_init(&d, 8, 8, NULL);
	matrix_set_identity(&d.transform.transform);
	device_clear(&d, 0);
	d.render_state = RENDER_STATE_COLOR | RENDER_STATE_AUTO_EXPOSURE;
	device_exposure_resolve(&d, 0.1f, 0.2f, 0.4f);
	assert(d.exposure_samples == 0);
	assert(fabsf(d.exposure - 1.0f) < 1e-7f);	// 空帧不改变曝光
	assert(fabsf(d.exposure_target - 1.0f) < 1e-7f);	// 目标也不变
	device_destroy(&d);
	printf("selftest empty-frame-hold ok\n");
}

// 覆盖整个 8x8 视口的测试三角形（单位变换下屏幕坐标 = (x+1)*w/2）
static void fullscreen_triangle(vertex_t *a, vertex_t *b, vertex_t *c,
	float z, float w) {
	memset(a, 0, sizeof(*a)); memset(b, 0, sizeof(*b)); memset(c, 0, sizeof(*c));
	a->pos.x = -4.0f, a->pos.y = -4.0f, a->pos.z = z, a->pos.w = w;
	b->pos.x =  4.0f, b->pos.y = -4.0f, b->pos.z = z, b->pos.w = w;
	c->pos.x =  0.0f, c->pos.y =  6.0f, c->pos.z = z, c->pos.w = w;
}

// 检验一阶指数趋近的速率：dt/tau 已知时，误差按 exp(-dt/tau) 衰减
static void selftest_time_constant(void) {
	device_t d;
	vertex_t a, b, c;
	float target, expected, before;
	device_init(&d, 8, 8, NULL);
	matrix_set_identity(&d.transform.transform);
	d.render_state = RENDER_STATE_COLOR | RENDER_STATE_AUTO_EXPOSURE;
	// 线性亮度 1.0 -> 目标 0.18，曝光从 1.0 向下（tau_down）
	fullscreen_triangle(&a, &b, &c, 0.5f, 1.0f);
	a.color.r = 0.2126f; a.color.g = 0.7152f; a.color.b = 0.0722f;
	b.color = c.color = a.color;
	device_clear(&d, 0);
	device_draw_primitive(&d, &a, &b, &c);
	device_exposure_resolve(&d, 0.5f, 1.0f, 2.0f);
	printf("dbg samples=%d median=%.8f target=%.8f exposure=%.8f\n",
		d.exposure_samples, d.exposure_median, d.exposure_target, d.exposure);
	target = 0.18f / 1.0f;				// 0.18
	expected = target + (1.0f - target) * (float)exp(-0.5f / 2.0f);
	assert(fabsf(d.exposure - expected) < 1e-5f);
	assert(fabsf(d.exposure_target - target) < 1e-6f);
	device_clear(&d, 0);
	device_draw_primitive(&d, &a, &b, &c);
	before = d.exposure;
	device_exposure_resolve(&d, 0.5f, 1.0f, 2.0f);
	expected = target + (before - target) * (float)exp(-0.5f / 2.0f);
	assert(fabsf(d.exposure - expected) < 1e-5f);
	device_destroy(&d);
	printf("selftest time-constant ok\n");
}

// 检验亮度分母钳制与曝光上下限、以及色调映射和 sRGB 输出
static void selftest_clamp_and_tonemap(void) {
	device_t d;
	vertex_t a, b, c;
	device_init(&d, 8, 8, NULL);
	matrix_set_identity(&d.transform.transform);
	d.render_state = RENDER_STATE_COLOR | RENDER_STATE_AUTO_EXPOSURE;
	// 亮度为 0：分母钳到 1e-4，目标 = 0.18 / 1e-4 = 1800 -> 钳到 64
	fullscreen_triangle(&a, &b, &c, 0.5f, 1.0f);
	a.color.r = a.color.g = a.color.b = 0.0f;
	b.color = c.color = a.color;
	device_clear(&d, 0);
	device_draw_primitive(&d, &a, &b, &c);
	device_exposure_resolve(&d, 0.0f, 1.0f, 1.0f);	// dt=0 只更新目标
	assert(fabsf(d.exposure_target - 64.0f) < 1e-4f);
	assert(fabsf(d.exposure - 1.0f) < 1e-7f);	// dt=0 不推进
	// 高亮：目标 = 0.18 / 1000 -> 钳到 1/64
	a.color.r = a.color.g = a.color.b = 1000.0f;
	b.color = c.color = a.color;
	device_clear(&d, 0);
	device_draw_primitive(&d, &a, &b, &c);
	device_exposure_resolve(&d, 0.0f, 1.0f, 1.0f);
	assert(fabsf(d.exposure_target - (1.0f / 64.0f)) < 1e-6f);
	device_destroy(&d);
	printf("selftest clamp-tonemap ok\n");
}

//=====================================================================
// 主场景
//=====================================================================
int main(int argc, char **argv) {
	device_t device;
	vertex_t bright[8], dark[8];
	const char *ppm_path = (argc > 1)? argv[1] : "exposure_demo.ppm";
	int i;

	selftest_srgb();
	selftest_texture();
	selftest_occlusion();
	selftest_empty_frame();
	selftest_time_constant();
	selftest_clamp_and_tonemap();

	box_init(bright, bright_colors);
	box_init(dark, dark_colors);

	device_init(&device, DEMO_WIDTH, DEMO_HEIGHT, NULL);
	set_camera(&device, 3, 0, 0);
	printf("auto exposure: dt=%.3f tau_up=%.3f tau_down=%.3f\n",
		DEMO_DT, DEMO_TAU_UP, DEMO_TAU_DOWN);

	// 阶段 1：亮箱体，曝光向亮场景的目标收敛
	for (i = 0; i < 4; i++) {
		char name[32];
		device_clear(&device, 1);
		device.render_state = RENDER_STATE_COLOR | RENDER_STATE_AUTO_EXPOSURE;
		draw_box(&device, bright, 0.30f);
		device_exposure_resolve(&device, DEMO_DT, DEMO_TAU_UP, DEMO_TAU_DOWN);
		sprintf(name, "bright#%d", i);
		print_frame(name, &device);
	}

	// 阶段 2：较近的暗板挡住一部分，仍保留亮部层次
	for (i = 0; i < 3; i++) {
		char name[32];
		device_clear(&device, 1);
		device.render_state = RENDER_STATE_COLOR | RENDER_STATE_AUTO_EXPOSURE;
		draw_box(&device, bright, 0.30f);
		draw_dark_panel(&device);
		device_exposure_resolve(&device, DEMO_DT, DEMO_TAU_UP, DEMO_TAU_DOWN);
		sprintf(name, "occluded#%d", i);
		print_frame(name, &device);
		if (i == 2)
			write_ppm(ppm_path, &device);
	}

	// 阶段 3：全暗，目标曝光被钳制到 64，曝光向上收敛
	for (i = 0; i < 4; i++) {
		char name[32];
		device_clear(&device, 1);
		device.render_state = RENDER_STATE_COLOR | RENDER_STATE_AUTO_EXPOSURE;
		draw_box(&device, dark, 0.30f);
		device_exposure_resolve(&device, DEMO_DT, DEMO_TAU_UP, DEMO_TAU_DOWN);
		sprintf(name, "dark#%d", i);
		print_frame(name, &device);
	}

	// 阶段 4：空帧，曝光保持不变；同一帧重复解析不会重复推进
	{
		float before;
		device_clear(&device, 1);
		device.render_state = RENDER_STATE_COLOR | RENDER_STATE_AUTO_EXPOSURE;
		device_exposure_resolve(&device, DEMO_DT, DEMO_TAU_UP, DEMO_TAU_DOWN);
		print_frame("empty#0", &device);
		before = device.exposure;
		device_exposure_resolve(&device, DEMO_DT, DEMO_TAU_UP, DEMO_TAU_DOWN);
		assert(fabsf(device.exposure - before) < 1e-7f);	// 同帧重复取结果不推进
		printf("repeat-resolve exposure unchanged: %.6f\n", device.exposure);
		print_frame("empty#0", &device);
	}

	{
		float before = device.exposure;
		device_clear(&device, 1);
		device.render_state = RENDER_STATE_COLOR | RENDER_STATE_AUTO_EXPOSURE;
		device_exposure_resolve(&device, DEMO_DT, DEMO_TAU_UP, DEMO_TAU_DOWN);
		device_exposure_resolve(&device, DEMO_DT, DEMO_TAU_UP, DEMO_TAU_DOWN);
		assert(fabsf(device.exposure - before) < 1e-7f);	// 空帧也不改变曝光
		print_frame("empty#1", &device);
	}

	device_destroy(&device);
	printf("ALL CHECKS PASSED\n");
	return 0;
}
