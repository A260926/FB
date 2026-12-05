// 随项目附带的几何字形材料（原创、CC0）。
// 所有字形在 100x100 的设计坐标系内定义，摆放时只做平移，不做缩放或翻转。
// stroke.rect 是笔画材料矩形；holes 是笔画内部被挖空的矩形（天然非材料区）。
// thin 标记细笔画，用于断笔风险检测。

export const DESIGN_SIZE = 100;
export const SEAL_SIZE = 200;

export const GLYPHS = {
  // 带孔笔画：块状笔画中央有一个方孔（类似“回”的简化轮廓）
  ring: {
    id: 'ring',
    name: '带孔笔画',
    strokes: [
      {
        id: 'ring-block',
        rect: { x: 18, y: 18, w: 64, h: 64 },
        holes: [
          { x: 40, y: 40, w: 20, h: 20 },
        ],
      },
    ],
  },

  // 相邻细线：两条平行的细笔画，间距很小，走刀横跨时容易断笔
  lines: {
    id: 'lines',
    name: '相邻细线',
    strokes: [
      { id: 'line-a', rect: { x: 24, y: 14, w: 10, h: 72 }, holes: [], thin: true },
      { id: 'line-b', rect: { x: 42, y: 14, w: 10, h: 72 }, holes: [], thin: true },
    ],
  },

  // 不对称字形：一竖一横组成的 L 形，左右上下都不对称
  asym: {
    id: 'asym',
    name: '不对称字形',
    strokes: [
      { id: 'asym-vert', rect: { x: 20, y: 14, w: 14, h: 72 }, holes: [] },
      { id: 'asym-foot', rect: { x: 20, y: 72, w: 58, h: 14 }, holes: [] },
    ],
  },
};

// 字形实例：把设计坐标平移到印面上的实际位置
export function placeGlyph(instance) {
  const glyph = GLYPHS[instance.glyphId];
  if (!glyph) throw new Error('unknown glyph: ' + instance.glyphId);
  const ox = instance.position.x;
  const oy = instance.position.y;
  return glyph.strokes.map((s) => ({
    key: instance.id + '/' + s.id,
    glyphInstanceId: instance.id,
    strokeId: s.id,
    thin: !!s.thin,
    rect: { x: s.rect.x + ox, y: s.rect.y + oy, w: s.rect.w, h: s.rect.h },
    holes: s.holes.map((h) => ({ x: h.x + ox, y: h.y + oy, w: h.w, h: h.h })),
  }));
}

export function allPlacedStrokes(instances) {
  return instances.flatMap(placeGlyph);
}
