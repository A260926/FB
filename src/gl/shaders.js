// 全部 GLSL 源码集中在此。注意：片元着色器里的透镜公式必须与
// src/domain/lenticular.js 的 selectView / toPanelCoords 逐行对应，
// Node 端的单元测试以领域模块为准，保证两边语义一致。

export const SCENE_VERT = `
attribute vec3 aPosition;
attribute vec3 aColor;
uniform mat4 uView;
uniform mat4 uProj;
varying vec3 vColor;
void main() {
  vColor = aColor;
  gl_Position = uProj * uView * vec4(aPosition, 1.0);
}
`;

export const SCENE_FRAG = `
precision mediump float;
varying vec3 vColor;
void main() { gl_FragColor = vec4(vColor, 1.0); }
`;

export const QUAD_VERT = `
attribute vec2 aPos; // 全屏三角带，位置即 NDC
varying vec2 vNdc;
void main() {
  vNdc = aPos;
  gl_Position = vec4(aPos, 0.0, 1.0);
}
`;

// 透镜输出模拟。所有角度换算都在物理面板坐标系完成。
export const LENTICULAR_FRAG = `
precision highp float;
varying vec2 vNdc;
uniform sampler2D uQuilt;
uniform vec2  uDisplay;      // 显示缓冲像素尺寸
uniform vec2  uQuiltSize;    // quilt 纹理像素尺寸
uniform int   uRotation;     // 0|90|180|270
uniform float uPitch;        // 透镜节距（子像素单位）
uniform float uSlope;        // 透镜斜率（子像素/面板行）
uniform float uCenterPhase;  // 中心相位（子像素）
uniform int   uViews;
uniform int   uCols;
uniform int   uRows;
uniform int   uSubCount;     // 每像素子像素数（3 或 4）
uniform int   uTileOfView[16];
uniform int   uSubOrder[4];  // 0=R 1=G 2=B 3=W
uniform int   uMode;         // 0=透镜模拟 1=单视点 2=quilt 总览
uniform int   uSingleView;
const vec3 MAGENTA = vec3(1.0, 0.0, 1.0);

// 与 domain/toPanelCoords 相同的整数映射（左上原点）。
ivec2 toPanel(ivec2 d, int W, int H) {
  if (uRotation == 0)   return d;
  if (uRotation == 90)  return ivec2(d.y, W - 1 - d.x);
  if (uRotation == 180) return ivec2(W - 1 - d.x, H - 1 - d.y);
  if (uRotation == 270) return ivec2(H - 1 - d.y, d.x);
  return d; // 非法旋转兜底（UI 只提供 0/90/180/270）
}

// 图块序号 -> 纹理 UV 矩形（左下原点），与 domain/tileUVRect 对应。
vec4 tileRect(int tile) {
  int r = tile / uCols;
  int c = tile - r * uCols;
  float fw = 1.0 / float(uCols);
  float fh = 1.0 / float(uRows);
  float v0 = float(uRows - 1 - r) * fh;
  return vec4(float(c) * fw, v0, float(c + 1) * fw, v0 + fh);
}

// 在图块内部按显示归一化坐标采样，边缘内缩半纹素，绝不采到相邻图块。
vec3 sampleTile(int tile, vec2 fDisplay) {
  vec4 rc = tileRect(tile);
  vec2 halfTex = vec2(0.5) / uQuiltSize;
  vec2 uv;
  uv.x = mix(rc.x + halfTex.x, rc.z - halfTex.x, fDisplay.x);
  uv.y = mix(rc.y + halfTex.y, rc.w - halfTex.y, 1.0 - fDisplay.y);
  return texture2D(uQuilt, uv).rgb;
}

void main() {
  int W = int(uDisplay.x);
  int H = int(uDisplay.y);
  ivec2 disp = ivec2(floor(gl_FragCoord.x), floor(uDisplay.y - gl_FragCoord.y)); // 左上原点整数像素
  vec2 fDisplay = vec2(float(disp.x) / max(1.0, float(W - 1)),
                       float(disp.y) / max(1.0, float(H - 1)));

  // 模式 2：直接总览整张 quilt。
  if (uMode == 2) {
    vec2 uv = vec2(gl_FragCoord.x / uDisplay.x, gl_FragCoord.y / uDisplay.y);
    gl_FragColor = vec4(texture2D(uQuilt, uv).rgb, 1.0);
    return;
  }

  // 模式 1：单视点检查，整屏显示一个图块（无子像素拆分）。
  if (uMode == 1) {
    // ES 1.00 片段着色器只允许循环索引访问 uniform 数组。
    int tile = -1;
    for (int v = 0; v < 16; v++) {
      if (v == uSingleView) { tile = uTileOfView[v]; }
    }
    gl_FragColor = vec4(sampleTile(tile, fDisplay), 1.0);
    return;
  }

  // 模式 0：先换算物理面板坐标，再按子像素做透镜相位选择。
  ivec2 pan = toPanel(disp, W, H);
  vec3 outColor = vec3(0.0);

  for (int k = 0; k < 4; k++) {
    if (k >= uSubCount) break;
    float subX = float(pan.x * uSubCount + k);
    float phase = (subX - uSlope * float(pan.y) + uCenterPhase) / uPitch;
    int view = int(mod(floor(phase), float(uViews)));
    // ES 1.00 片段着色器只允许循环索引访问 uniform 数组，故用循环查找。
    int tile = -1;
    for (int v = 0; v < 16; v++) {
      if (v == view) { tile = uTileOfView[v]; }
    }

    // 空格 / 未初始化保护：selectView 的模运算保证 view ∈ [0,views)，
    // tileOfView 只把有效视点映射到有效图块；若配置被破坏，用品红暴露。
    // 此外 quilt 在渲染前整体清屏，空格图块也是已初始化的确定颜色。
    if (view < 0 || view >= uViews || tile < 0) {
      outColor = MAGENTA;
      break;
    }
    vec3 rgb = sampleTile(tile, fDisplay);
    int ch = uSubOrder[k];
    if (ch == 0) outColor.r = rgb.r;
    else if (ch == 1) outColor.g = rgb.g;
    else if (ch == 2) outColor.b = rgb.b;
    else { // W 子像素：写入三个通道
      outColor.r = rgb.r; outColor.g = rgb.g; outColor.b = rgb.b;
    }
  }
  gl_FragColor = vec4(outColor, 1.0);
}
`;
