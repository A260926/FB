/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <string>
#include <memory>
#include <vector>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include "Base/Buffer.h"
#include "Base/GLMInc.h"

namespace SoftGL {

enum WrapMode {
  Wrap_REPEAT,
  Wrap_MIRRORED_REPEAT,
  Wrap_CLAMP_TO_EDGE,
  Wrap_CLAMP_TO_BORDER,
};

enum FilterMode {
  Filter_NEAREST,
  Filter_LINEAR,
  Filter_NEAREST_MIPMAP_NEAREST,
  Filter_LINEAR_MIPMAP_NEAREST,
  Filter_NEAREST_MIPMAP_LINEAR,
  Filter_LINEAR_MIPMAP_LINEAR,
};

enum CubeMapFace {
  TEXTURE_CUBE_MAP_POSITIVE_X = 0,
  TEXTURE_CUBE_MAP_NEGATIVE_X = 1,
  TEXTURE_CUBE_MAP_POSITIVE_Y = 2,
  TEXTURE_CUBE_MAP_NEGATIVE_Y = 3,
  TEXTURE_CUBE_MAP_POSITIVE_Z = 4,
  TEXTURE_CUBE_MAP_NEGATIVE_Z = 5,
};

enum BorderColor {
  Border_BLACK = 0,
  Border_WHITE,
};

// 颜色链模式（显式开启的线性光色彩链）。
// Legacy 为默认旧字节链路：采样沿用既有字节过滤/归一化，绘制沿用既有字节混合/量化，结果保持原值。
// Linear  : RGBA8 字节本身就是线性值，采样时 RGB 只做 c/255；目标在线性域混合后按 c*255 截断量化。
// SRGB    : RGBA8 字节按 sRGB 编码存储，采样逐纹素先解码到线性浮点再参与过滤；
//           目标在线性域完成混合后再编码回 sRGB 字节，alpha 始终不做 gamma。
// 新链路目前只支持 2D RGBA8 的颜色纹理与 1x/4x 颜色附件；FLOAT32、Cube、深度附件设置
// Linear/SRGB 会被明确拒绝。
enum ColorSpaceMode {
  ColorSpace_Legacy = 0,
  ColorSpace_Linear = 1,
  ColorSpace_SRGB = 2,
};

// sRGB 传递函数：字节归一化值 c -> 线性值（按题目公式，用 double 求值避免端点量化误差）
inline double colorSrgbDecode(double c) {
  if (c <= 0.04045) {
    return c / 12.92;
  }
  return std::pow((c + 0.055) / 1.055, 2.4);
}

// sRGB 传递函数：线性值 l -> 字节归一化编码值
inline double colorSrgbEncode(double l) {
  if (l <= 0.0031308) {
    return 12.92 * l;
  }
  return 1.055 * std::pow(l, 1.0 / 2.4) - 0.055;
}

// RGBA8 字节 -> 真正的线性浮点 RGBA（各分量 0..1）。
// alpha 始终是字节归一化后的线性值，不做 sRGB 解码。
inline glm::vec4 colorDecodeBytes(const glm::u8vec4 &c, ColorSpaceMode mode) {
  glm::vec4 linear(static_cast<float>(c.r) / 255.f,
                  static_cast<float>(c.g) / 255.f,
                  static_cast<float>(c.b) / 255.f,
                  static_cast<float>(c.a) / 255.f);
  if (mode == ColorSpace_SRGB) {
    linear.r = static_cast<float>(colorSrgbDecode(static_cast<double>(c.r) / 255.0));
    linear.g = static_cast<float>(colorSrgbDecode(static_cast<double>(c.g) / 255.0));
    linear.b = static_cast<float>(colorSrgbDecode(static_cast<double>(c.b) / 255.0));
  }
  return linear;
}

// 线性浮点 RGBA（0..1）-> 指定模式的 RGBA8 字节。
// 量化沿用旧路径 glm::u8vec4(float*255) 的 static_cast 截断规则（正数即 floor）；
// 仅加 1e-9 归一化epsilon 消除传递函数在 0/1 端点的浮点舍入误差（不影响任何真实中间值）。
inline uint8_t colorQuantizeByte(double normalized) {
  double c = glm::clamp(normalized, 0.0, 1.0);
  int q = static_cast<int>(std::floor(c * 255.0 + 1e-9));
  return static_cast<uint8_t>(glm::clamp(q, 0, 255));
}

inline glm::u8vec4 colorEncodeBytes(const glm::vec4 &linearColor, ColorSpaceMode mode) {
  double r = static_cast<double>(linearColor.r);
  double g = static_cast<double>(linearColor.g);
  double b = static_cast<double>(linearColor.b);
  double a = static_cast<double>(linearColor.a);
  if (mode == ColorSpace_SRGB) {
    r = colorSrgbEncode(glm::clamp(r, 0.0, 1.0));
    g = colorSrgbEncode(glm::clamp(g, 0.0, 1.0));
    b = colorSrgbEncode(glm::clamp(b, 0.0, 1.0));
  }
  return glm::u8vec4(colorQuantizeByte(r), colorQuantizeByte(g),
                     colorQuantizeByte(b), colorQuantizeByte(a));
}


struct SamplerDesc {
  FilterMode filterMin = Filter_NEAREST;
  FilterMode filterMag = Filter_NEAREST;

  WrapMode wrapS = Wrap_CLAMP_TO_EDGE;
  WrapMode wrapT = Wrap_CLAMP_TO_EDGE;
  WrapMode wrapR = Wrap_CLAMP_TO_EDGE;

  BorderColor borderColor = Border_BLACK;
};

enum TextureType {
  TextureType_2D,
  TextureType_CUBE,
};

enum TextureFormat {
  TextureFormat_RGBA8 = 0,      // RGBA8888
  TextureFormat_FLOAT32 = 1,    // Float32
};

enum TextureUsage {
  TextureUsage_Sampler = 1 << 0,
  TextureUsage_UploadData = 1 << 1,
  TextureUsage_AttachmentColor = 1 << 2,
  TextureUsage_AttachmentDepth = 1 << 3,
  TextureUsage_RendererOutput = 1 << 4,
};

// 新色彩链仅支持 2D RGBA8 颜色资源（1x 与 4x 颜色目标均为该格式）。
// FLOAT32、Cube、深度附件（FLOAT32）设置 Linear/SRGB 时由调用方明确拒绝。
inline bool colorSpaceModeSupported(TextureType type, TextureFormat format, ColorSpaceMode mode) {
  return mode == ColorSpace_Legacy ||
         (type == TextureType_2D && format == TextureFormat_RGBA8);
}

struct TextureDesc {
  int width = 0;
  int height = 0;
  TextureType type = TextureType_2D;
  TextureFormat format = TextureFormat_RGBA8;
  uint32_t usage = TextureUsage_Sampler;
  bool useMipmaps = false;
  bool multiSample = false;
  std::string tag;
};

class Texture : public TextureDesc {
 public:
  virtual ~Texture() = default;

  inline uint32_t getLevelWidth(uint32_t level) {
    return std::max(1, width >> level);
  }

  inline uint32_t getLevelHeight(uint32_t level) {
    return std::max(1, height >> level);
  }

  virtual int getId() const = 0;
  virtual void setSamplerDesc(SamplerDesc &sampler) {};
  virtual void initImageData() {};
  virtual void setImageData(const std::vector<std::shared_ptr<Buffer<RGBA>>> &buffers) {};
  virtual void setImageData(const std::vector<std::shared_ptr<Buffer<float>>> &buffers) {};
  virtual void dumpImage(const char *path, uint32_t layer, uint32_t level) = 0;

  // 颜色纹理作为采样源时的色彩链模式。
  // 模式在下次真实绑定（UniformSampler::setTexture / 采样器重新 setTexture）时生效，
  // 采样器与线程 Shader 副本都不缓存上一张纹理的模式。
  // FLOAT32、Cube 等非 2D RGBA8 资源设置 Linear/SRGB 会明确抛出 std::runtime_error。
  void setColorSpaceMode(ColorSpaceMode mode) {
    if (!colorSpaceModeSupported(type, format, mode)) {
      throw std::runtime_error(
          "ColorSpace_Linear/ColorSpace_SRGB is only supported on 2D RGBA8 color textures");
    }
    colorSpaceMode_ = mode;
  }

  ColorSpaceMode getColorSpaceMode() const {
    return colorSpaceMode_;
  }

 protected:
  ColorSpaceMode colorSpaceMode_ = ColorSpace_Legacy;
};

}
