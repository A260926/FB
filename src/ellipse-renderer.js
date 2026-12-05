/**
 * WebGL 椭圆场渲染器。
 *
 * 只负责“把解析得到的电场端点椭圆画出来”，不参与任何物理计算。
 * 当强度处于消光阈值以下时，调用方传入 empty=true，着色器不会把噪声
 * 归一化放大，整个画面保持空白，由 Canvas 叠加层标出消光。
 */

const VERTEX_SHADER = `
attribute vec2 aPosition;
varying vec2 vUv;
void main() {
  vUv = (aPosition + 1.0) * 0.5;
  gl_Position = vec4(aPosition, 0.0, 1.0);
}
`;

const FRAGMENT_SHADER = `
precision mediump float;

uniform vec2 uResolution;
uniform vec2 uCenter;
uniform float uA;
uniform float uB;
uniform float uAngle;
uniform float uEmpty;
uniform float uScale;
uniform float uLine;
uniform vec3 uColor;

varying vec2 vUv;

void main() {
  if (uEmpty > 0.5) {
    // 消光：输出全透明，绝不把残余噪声归一化成亮轨迹。
    gl_FragColor = vec4(0.0);
    return;
  }

  float unit = min(uResolution.x, uResolution.y);
  vec2 halfView = vec2(uResolution.x / unit, uResolution.y / unit);
  vec2 p = (vUv * 2.0 - 1.0) * halfView;
  vec2 rel = p - uCenter;

  float c = cos(uAngle);
  float s = sin(uAngle);
  // vUv 与 WebGL 裁剪空间一致（y 向上），因此直接使用数学取向 ψ：
  // 把 rel 旋转 −ψ 到椭圆长轴坐标系。
  vec2 q = vec2(c * rel.x + s * rel.y, -s * rel.x + c * rel.y);

  // 退化为线段时保留一根约一个像素的可见笔触，但绝不放大长度。
  float px = max(uLine, 0.0005);
  float a = max(uA, px);
  float b = max(uB, px);

  // 用隐函数 F = sqrt((x/a)^2+(y/b)^2) - 1 的一阶距离估计，
  // 对细长椭圆也稳定：d ≈ (ρ-1)·ρ / |∇ρ|。
  float gx = q.x / (a * a);
  float gy = q.y / (b * b);
  float grad = sqrt(gx * gx + gy * gy);
  float rho = sqrt((q.x * q.x) / (a * a) + (q.y * q.y) / (b * b));
  float dist = (rho - 1.0) * rho / max(grad, 1.0e-4);
  if (rho < 1.0e-4) dist = -min(a, b);

  float fill = 1.0 - smoothstep(-px * 1.1, px * 1.1, dist);
  float ring = 1.0 - smoothstep(px * 0.55, px * 2.4, abs(dist));
  float glow = exp(-max(dist, 0.0) / (px * 7.0));

  float alpha = fill * 0.15 + ring * 0.92 + glow * 0.05;
  gl_FragColor = vec4(uColor * alpha, alpha);
}
`;

function compileShader(gl, type, source) {
  const shader = gl.createShader(type);
  gl.shaderSource(shader, source);
  gl.compileShader(shader);
  if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) {
    const log = gl.getShaderInfoLog(shader) || 'unknown shader error';
    gl.deleteShader(shader);
    throw new Error(`着色器编译失败: ${log}`);
  }
  return shader;
}

function createProgram(gl) {
  const vertex = compileShader(gl, gl.VERTEX_SHADER, VERTEX_SHADER);
  const fragment = compileShader(gl, gl.FRAGMENT_SHADER, FRAGMENT_SHADER);
  const program = gl.createProgram();
  gl.attachShader(program, vertex);
  gl.attachShader(program, fragment);
  gl.linkProgram(program);
  gl.deleteShader(vertex);
  gl.deleteShader(fragment);
  if (!gl.getProgramParameter(program, gl.LINK_STATUS)) {
    const log = gl.getProgramInfoLog(program) || 'unknown link error';
    gl.deleteProgram(program);
    throw new Error(`着色器链接失败: ${log}`);
  }
  return program;
}

/**
 * @param {HTMLCanvasElement} canvas
 * @returns {{supported: boolean, resize: Function, render: Function, dispose: Function}}
 */
export function createEllipseRenderer(canvas) {
  const options = {
    alpha: true,
    antialias: true,
    premultipliedAlpha: true,
    preserveDrawingBuffer: false,
    powerPreference: 'low-power',
  };

  let gl = null;
  try {
    gl = canvas.getContext('webgl', options) || canvas.getContext('experimental-webgl', options);
  } catch {
    gl = null;
  }

  if (!gl) {
    return {
      supported: false,
      resize() {},
      render() {},
      dispose() {},
    };
  }

  let program;
  try {
    program = createProgram(gl);
  } catch (error) {
    console.warn(error);
    return {
      supported: false,
      resize() {},
      render() {},
      dispose() {},
    };
  }

  const buffer = gl.createBuffer();
  gl.bindBuffer(gl.ARRAY_BUFFER, buffer);
  gl.bufferData(
    gl.ARRAY_BUFFER,
    new Float32Array([-1, -1, 1, -1, -1, 1, -1, 1, 1, -1, 1, 1]),
    gl.STATIC_DRAW,
  );

  const positionLocation = gl.getAttribLocation(program, 'aPosition');
  const uniforms = {
    resolution: gl.getUniformLocation(program, 'uResolution'),
    center: gl.getUniformLocation(program, 'uCenter'),
    a: gl.getUniformLocation(program, 'uA'),
    b: gl.getUniformLocation(program, 'uB'),
    angle: gl.getUniformLocation(program, 'uAngle'),
    empty: gl.getUniformLocation(program, 'uEmpty'),
    scale: gl.getUniformLocation(program, 'uScale'),
    line: gl.getUniformLocation(program, 'uLine'),
    color: gl.getUniformLocation(program, 'uColor'),
  };

  let pixelRatio = 1;

  function resize(cssPixelRatio) {
    const rect = canvas.getBoundingClientRect();
    const dpr = cssPixelRatio || Math.min(window.devicePixelRatio || 1, 2);
    const width = Math.max(1, Math.round((rect.width || canvas.clientWidth || 300) * dpr));
    const height = Math.max(1, Math.round((rect.height || canvas.clientHeight || 300) * dpr));
    if (canvas.width !== width || canvas.height !== height) {
      canvas.width = width;
      canvas.height = height;
    }
    pixelRatio = dpr;
    gl.viewport(0, 0, canvas.width, canvas.height);
  }

  /**
   * @param {object} frame
   * @param {boolean} frame.empty 消光时不再绘制噪声轨迹
   * @param {number} frame.semiMajorPx
   * @param {number} frame.semiMinorPx
   * @param {number} frame.angleRad 长轴相对 +x 的角度（屏幕数学坐标）
   * @param {number} frame.centerX 归一化视口坐标（0..1，x）
   * @param {number} frame.centerY 归一化视口坐标（0..1，y，向上为正）
   * @param {[number, number, number]} frame.color 0..1 RGB
   */
  function render(frame) {
    gl.clearColor(0, 0, 0, 0);
    gl.clear(gl.COLOR_BUFFER_BIT);
    gl.useProgram(program);
    gl.bindBuffer(gl.ARRAY_BUFFER, buffer);
    gl.enableVertexAttribArray(positionLocation);
    gl.vertexAttribPointer(positionLocation, 2, gl.FLOAT, false, 0, 0);

    const unit = Math.min(canvas.width, canvas.height);
    const scale = Math.max(unit / 2, 1);
    // semiMajorPx/semiMinorPx 以 CSS 像素为单位；WebGL 视口使用设备像素。
    const cssToDevice = frame.cssToDevice || pixelRatio;

    gl.uniform2f(uniforms.resolution, canvas.width, canvas.height);
    gl.uniform2f(
      uniforms.center,
      (frame.centerX * 2 - 1) * (canvas.width / unit),
      (frame.centerY * 2 - 1) * (canvas.height / unit),
    );
    gl.uniform1f(uniforms.a, (frame.semiMajorPx * cssToDevice) / scale);
    gl.uniform1f(uniforms.b, (frame.semiMinorPx * cssToDevice) / scale);
    gl.uniform1f(uniforms.angle, frame.angleRad);
    gl.uniform1f(uniforms.empty, frame.empty ? 1 : 0);
    gl.uniform1f(uniforms.scale, scale);
    gl.uniform1f(uniforms.line, cssToDevice / scale);
    const color = frame.color || [0.35, 0.86, 1.0];
    gl.uniform3f(uniforms.color, color[0], color[1], color[2]);
    gl.enable(gl.BLEND);
    gl.blendFunc(gl.ONE, gl.ONE);
    gl.drawArrays(gl.TRIANGLES, 0, 6);
  }

  function dispose() {
    gl.deleteBuffer(buffer);
    gl.deleteProgram(program);
    const extension = gl.getExtension('WEBGL_lose_context');
    if (extension) extension.loseContext();
  }

  return { supported: true, resize, render, dispose, get pixelRatio() { return pixelRatio; } };
}
