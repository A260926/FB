/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <memory>
#include "Texture.h"

namespace SoftGL {

struct FrameBufferAttachment {
  std::shared_ptr<Texture> tex = nullptr;
  uint32_t layer = 0; // for cube map
  uint32_t level = 0;

  // 颜色附件（绘制目标）侧的色彩链模式，与纹理采样侧的 Texture::setColorSpaceMode 相互独立。
  // 默认 ColorSpace_Legacy，走旧字节清除/混合/量化/resolve 路径。
  ColorSpaceMode colorSpace = ColorSpace_Legacy;
};

class FrameBuffer {
 public:
  explicit FrameBuffer(bool offscreen) : offscreen_(offscreen) {}

  virtual int getId() const = 0;
  virtual bool isValid() = 0;

  virtual void setColorAttachment(std::shared_ptr<Texture> &color, int level) {
    colorAttachment_.tex = color;
    colorAttachment_.layer = 0;
    colorAttachment_.level = level;
    colorAttachment_.colorSpace = ColorSpace_Legacy;  // 新附件不沿用上一个目标的模式
    colorReady_ = true;
  };

  virtual void setColorAttachment(std::shared_ptr<Texture> &color, CubeMapFace face, int level) {
    colorAttachment_.tex = color;
    colorAttachment_.layer = face;
    colorAttachment_.level = level;
    colorAttachment_.colorSpace = ColorSpace_Legacy;
    colorReady_ = true;
  };

  virtual void setDepthAttachment(std::shared_ptr<Texture> &depth) {
    depthAttachment_.tex = depth;
    depthAttachment_.layer = 0;
    depthAttachment_.level = 0;
    depthReady_ = true;
  };

  // 为当前颜色附件选择 Legacy/Linear/SRGB 目标色彩链。
  // 必须在附加 2D RGBA8 颜色纹理之后调用；FLOAT32/Cube/深度等资源设置新模式会明确拒绝。
  // 模式在下一次 beginRenderPass/draw 真实使用该附件时生效。
  void setColorAttachmentColorSpace(ColorSpaceMode mode) {
    if (mode != ColorSpace_Legacy) {
      if (!colorReady_ || !colorAttachment_.tex) {
        throw std::runtime_error(
            "setColorAttachmentColorSpace: attach a 2D RGBA8 color texture first");
      }
      const TextureDesc &desc = *colorAttachment_.tex;
      if (!colorSpaceModeSupported(desc.type, desc.format, mode)) {
        throw std::runtime_error(
            "ColorSpace_Linear/ColorSpace_SRGB color attachment requires a 2D RGBA8 texture");
      }
    }
    colorAttachment_.colorSpace = mode;
  }

  ColorSpaceMode getColorAttachmentColorSpace() const {
    return colorAttachment_.colorSpace;
  }

  inline const FrameBufferAttachment &getColorAttachment() const {
    return colorAttachment_;
  }

  inline const FrameBufferAttachment &getDepthAttachment() const {
    return depthAttachment_;
  }

  inline bool isColorReady() const {
    return colorReady_;
  }

  inline bool isDepthReady() const {
    return depthReady_;
  }

  inline bool isMultiSample() const {
    if (colorReady_) {
      return getColorAttachment().tex->multiSample;
    }
    if (depthReady_) {
      return getDepthAttachment().tex->multiSample;
    }

    return false;
  }

  inline bool isOffscreen() const {
    return offscreen_;
  }

  inline void setOffscreen(bool offscreen) {
    offscreen_ = offscreen;
  }

 protected:
  bool offscreen_ = false;
  bool colorReady_ = false;
  bool depthReady_ = false;

  // TODO MTR
  FrameBufferAttachment colorAttachment_{};
  FrameBufferAttachment depthAttachment_{};
};

}
