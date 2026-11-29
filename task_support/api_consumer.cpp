#include "task_support/scene_fixture.h"
#include "Render/Software/TrimmedPatchSoft.h"
#include <stdexcept>
namespace {
class PatchShader final: public SolidShader {
 public:
 PatchShader():SolidShader(false) {}
 void shaderMain() override { gl->FragColor={gl->PatchCoord.x,gl->PatchCoord.y,0,1}; }
 std::shared_ptr<ShaderSoft> clone() override { return std::make_shared<PatchShader>(*this); }
};
struct PatchProbe {
 PatchProbe() {
  RendererSoft renderer;
  TextureDesc desc;desc.width=1;desc.height=1;desc.multiSample=false;
  desc.format=TextureFormat_RGBA8;desc.usage=TextureUsage_AttachmentColor;
  auto color=renderer.createTexture(desc);color->initImageData();
  desc.format=TextureFormat_FLOAT32;desc.usage=TextureUsage_AttachmentDepth;
  auto depth=renderer.createTexture(desc);depth->initImageData();
  auto fbo=renderer.createFrameBuffer(true);fbo->setColorAttachment(color,0);fbo->setDepthAttachment(depth);
  auto program=renderer.createShaderProgram();auto *soft=dynamic_cast<ShaderProgramSoft*>(program.get());
  if(!soft->SetShaders(std::make_shared<SolidShader>(true),std::make_shared<PatchShader>())) throw std::runtime_error("probe shader");
  RenderStates state;state.depthTest=true;state.depthFunc=DepthFunc_LESS;auto pipeline=renderer.createPipelineStates(state);
  ClearStates clear;clear.colorFlag=true;clear.depthFlag=true;clear.clearColor={0,0,0,1};
  renderer.beginRenderPass(fbo,clear);renderer.setViewPort(0,0,1,1);renderer.setShaderProgram(program);renderer.setPipelineStates(pipeline);
  TrimmedPatchSoft patch;patch.id=7;
  for(int j=0;j<4;++j)for(int i=0;i<4;++i)patch.control[4*j+i]={{-1+2*i/3.,-1+2*j/3.,.25},1};
  auto stats=renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{patch},glm::dmat4(1),PatchOptionsSoft{});
  auto pixel=*dynamic_cast<TextureSoft<RGBA>*>(color.get())->getImage().getBuffer(0)->buffer->get(0,0);
  auto z=*dynamic_cast<TextureSoft<float>*>(depth.get())->getImage().getBuffer(0)->buffer->get(0,0);
  if(stats.roots<1 || stats.shadedRoots!=1 || std::abs(int(pixel.r)-127)>1 || std::abs(int(pixel.g)-127)>1 || pixel.b!=0 || pixel.a!=255 || !std::isfinite(z) || std::abs(z-.25f)>2e-6) throw std::runtime_error("patch planar production probe");
  renderer.endRenderPass();
 }
} patch_probe;
}
