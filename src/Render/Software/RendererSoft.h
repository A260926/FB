/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include "RendererInternal.h"
#include "Base/Geometry.h"
#include "Base/ThreadPool.h"
#include "Render/Renderer.h"
#include "Render/Software/DistortionSoft.h"
#include "Render/Software/VertexSoft.h"
#include "Render/Software/FramebufferSoft.h"

namespace SoftGL {

class RendererSoft : public Renderer {
 public:
  RendererType type() override { return Renderer_SOFT; }

  // framebuffer
  std::shared_ptr<FrameBuffer> createFrameBuffer(bool offscreen) override;

  // texture
  std::shared_ptr<Texture> createTexture(const TextureDesc &desc) override;

  // vertex
  std::shared_ptr<VertexArrayObject> createVertexArrayObject(const VertexArray &vertexArray) override;

  // shader program
  std::shared_ptr<ShaderProgram> createShaderProgram() override;

  // pipeline states
  std::shared_ptr<PipelineStates> createPipelineStates(const RenderStates &renderStates) override;

  // uniform
  std::shared_ptr<UniformBlock> createUniformBlock(const std::string &name, int size) override;
  std::shared_ptr<UniformSampler> createUniformSampler(const std::string &name, const TextureDesc &desc) override;

  // pipeline
  void beginRenderPass(std::shared_ptr<FrameBuffer> &frameBuffer, const ClearStates &states) override;
  void setViewPort(int x, int y, int width, int height) override;
  void setVertexArrayObject(std::shared_ptr<VertexArrayObject> &vao) override;
  void setShaderProgram(std::shared_ptr<ShaderProgram> &program) override;
  void setShaderResources(std::shared_ptr<ShaderResources> &resources) override;
  void setPipelineStates(std::shared_ptr<PipelineStates> &states) override;
  void draw() override;
  void endRenderPass() override;
  void waitIdle() override;

  // Layered thin-sheet distortion capture.
  // beginDistortionCapture() freezes every color/depth sample of the current
  // render pass attachments.  Subsequent draws run the full vertex/clip/shade
  // path but only record thin-sheet fragments that pass the frozen opaque
  // depth; attachments are not written.  Returns null when the capture is
  // rejected (invalid weights, unsupported primitive mode, ...).
  void beginDistortionCapture();
  std::shared_ptr<const DistortionCaptureSoft> endDistortionCapture();

 public:
  inline void setEnableEarlyZ(bool enable) { earlyZ_ = enable; };

 private:
  void processVertexShader();
  void processPrimitiveAssembly();
  void processClipping();
  void processPerspectiveDivide();
  void processViewportTransform();
  void processFaceCulling();
  void processRasterization();
  void processFragmentShader(glm::vec4 &screenPos, bool frontFacing, void *varyings, ShaderProgramSoft *shader);
  void processPerSampleOperations(int x, int y, float depth, const glm::vec4 &color, int sample);
  bool processDepthTest(int x, int y, float depth, int sample, bool skipWrite);
  void processColorBlending(int x, int y, glm::vec4 &color, int sample);

  void processPointAssembly();
  void processLineAssembly();
  void processPolygonAssembly();

  void clippingPoint(PrimitiveHolder &point);
  void clippingLine(PrimitiveHolder &line, bool postVertexProcess = false);
  void clippingTriangle(PrimitiveHolder &triangle, std::vector<PrimitiveHolder> &appendPrimitives);

  void interpolateVertex(VertexHolder &out, VertexHolder &v0, VertexHolder &v1, float t);
  void interpolateLinear(float *varsOut, const float *varsIn[2], size_t elemCnt, float t);
  void interpolateBarycentric(float *varsOut, const float *varsIn[3], size_t elemCnt, glm::aligned_vec4 &bc);
  void interpolateBarycentricSIMD(float *varsOut, const float *varsIn[3], size_t elemCnt, glm::aligned_vec4 &bc);

  void rasterizationPoint(VertexHolder *v, float pointSize);
  void rasterizationLine(VertexHolder *v0, VertexHolder *v1, float lineWidth);
  void rasterizationTriangle(VertexHolder *v0, VertexHolder *v1, VertexHolder *v2, bool frontFacing,
                             uint64_t surfaceId);
  void rasterizationTriangleSetup(PixelQuadContext &quad, VertexHolder *const *vert);
  void rasterizationTriangleBlock(PixelQuadContext &quad, const BoundingBox &bounds, int blockSize, int blockX,
                                  int blockY);
  void rasterizationPolygons(std::vector<PrimitiveHolder> &primitives);
  void rasterizationPolygonsPoint(std::vector<PrimitiveHolder> &primitives);
  void rasterizationPolygonsLine(std::vector<PrimitiveHolder> &primitives);
  void rasterizationPolygonsTriangle(std::vector<PrimitiveHolder> &primitives);
  void rasterizationPixelQuad(PixelQuadContext &quad);

  bool earlyZTest(PixelQuadContext &quad);
  void multiSampleResolve();

  // distortion capture helpers
  void distortionRecordFragment(PixelQuadContext &quad, PixelContext &pixel, SampleContext &sample, int sampleIndex);

 private:
  inline RGBA *getFrameColor(int x, int y, int sample);
  inline float *getFrameDepth(int x, int y, int sample);
  inline void setFrameColor(int x, int y, const RGBA &color, int sample);

  size_t clippingNewVertex(size_t idx0, size_t idx1, float t, bool postVertexProcess = false);
  void vertexShaderImpl(VertexHolder &vertex);
  void perspectiveDivideImpl(VertexHolder &vertex);
  void viewportTransformImpl(VertexHolder &vertex);
  int countFrustumClipMask(glm::vec4 &clipPos);
  BoundingBox triangleBoundingBox(glm::vec4 *vert, float width, float height);

  bool barycentric(glm::aligned_vec4 *vert, glm::aligned_vec4 &v0, glm::aligned_vec4 &p, glm::aligned_vec4 &bc);

 private:
  Viewport viewport_{};
  PrimitiveType primitiveType_ = Primitive_TRIANGLE;
  FrameBufferSoft *fbo_ = nullptr;
  const RenderStates *renderState_ = nullptr;
  VertexArrayObjectSoft *vao_ = nullptr;
  ShaderProgramSoft *shaderProgram_ = nullptr;

  std::shared_ptr<ImageBufferSoft<RGBA>> fboColor_ = nullptr;
  std::shared_ptr<ImageBufferSoft<float>> fboDepth_ = nullptr;

  std::vector<VertexHolder> vertexes_;
  std::vector<PrimitiveHolder> primitives_;

  std::shared_ptr<float> varyings_ = nullptr;
  size_t varyingsCnt_ = 0;
  size_t varyingsAlignedCnt_ = 0;
  size_t varyingsAlignedSize_ = 0;

  float pointSize_ = 1.f;
  bool earlyZ_ = true;
  int rasterSamples_ = 1;
  int rasterBlockSize_ = 32;

  ThreadPool threadPool_;
  std::vector<PixelQuadContext> threadQuadCtx_;

  // ---- layered distortion capture state ----
  struct FrozenPlane {
    int width = 0;
    int height = 0;
    int sampleCount = 1;
    std::vector<glm::vec3> background;      // linear rgb per pixel sample
    std::vector<float> backgroundDepth;     // window depth per pixel sample
  };

  bool distortionActive_ = false;
  bool distortionRejected_ = false;
  FrozenPlane distortionFrozen_;

  // Fragment records are gathered concurrently and reconciled at end time:
  // one record per (pixel sample, surfaceId), keeping the smallest depth (then
  // the smallest surface id).  Task scheduling therefore cannot change the
  // captured layer set.
  struct DistortionRecord {
    DistortionFragmentSoft fragment;
    size_t order = 0; // deterministic tie-break for exact duplicates
  };
  std::vector<DistortionRecord> distortionRecords_;
};

}
