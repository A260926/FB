#include <cassert>
#include <iostream>
#include "Render/Software/RendererSoft.h"
#include "Viewer/Shader/Software/BasicSoft.h"
using namespace SoftGL;
int main(){
 RendererSoft r;
 TextureDesc td;td.width=64;td.height=64;td.usage=TextureUsage_AttachmentColor;
 auto color=r.createTexture(td);color->initImageData();
 td.format=TextureFormat_FLOAT32;td.usage=TextureUsage_AttachmentDepth;
 auto depth=r.createTexture(td);depth->initImageData();
 auto f=r.createFrameBuffer(true);f->setColorAttachment(color,0);f->setDepthAttachment(depth);
 ShaderBasic::ShaderAttributes vertices[3]{};
 vertices[0].a_position={-0.8f,-0.8f,0.25f};vertices[1].a_position={0.8f,-0.8f,0.25f};vertices[2].a_position={0.f,0.8f,0.25f};
 int32_t indices[]={0,1,2};VertexArray a;a.vertexSize=sizeof(vertices[0]);a.vertexesDesc={{3,sizeof(vertices[0]),0}};
 a.vertexesBuffer=reinterpret_cast<uint8_t*>(vertices);a.vertexesBufferLength=sizeof(vertices);a.indexBuffer=indices;a.indexBufferLength=sizeof(indices);
 auto vao=r.createVertexArrayObject(a);auto p=r.createShaderProgram();
 std::dynamic_pointer_cast<ShaderProgramSoft>(p)->SetShaders(std::make_shared<ShaderBasic::VS>(),std::make_shared<ShaderBasic::FS>());
 ShaderBasic::ShaderUniforms u{};u.u_modelViewProjectionMatrix=glm::mat4(1);u.u_baseColor={0.75f,0.25f,0.5f,1.f};u.u_pointSize=1;
 auto model=r.createUniformBlock("UniformsModel",offsetof(ShaderBasic::ShaderUniforms,u_enableLight));model->setData(&u,offsetof(ShaderBasic::ShaderUniforms,u_enableLight));
 auto mat=r.createUniformBlock("UniformsMaterial",sizeof(u)-offsetof(ShaderBasic::ShaderUniforms,u_enableLight));mat->setData(reinterpret_cast<uint8_t*>(&u)+offsetof(ShaderBasic::ShaderUniforms,u_enableLight),sizeof(u)-offsetof(ShaderBasic::ShaderUniforms,u_enableLight));
 auto resources=std::make_shared<ShaderResources>();resources->blocks[0]=model;resources->blocks[1]=mat;
 RenderStates rs;rs.depthTest=true;auto state=r.createPipelineStates(rs);
 ClearStates clear;clear.colorFlag=true;clear.depthFlag=true;r.beginRenderPass(f,clear);r.setViewPort(0,0,64,64);r.setVertexArrayObject(vao);r.setShaderProgram(p);r.setShaderResources(resources);r.setPipelineStates(state);r.draw();r.waitIdle();
 auto fb=std::dynamic_pointer_cast<FrameBufferSoft>(f);auto buf=fb->getColorBuffer()->buffer;auto zbuf=fb->getDepthBuffer()->buffer;
 auto c=*buf->get(32,32);float z=*zbuf->get(32,32);assert(c.r==191&&c.g==63&&c.b==127&&c.a==255);assert(std::abs(z-0.25f)<1e-6f);
 size_t count=0;for(size_t i=0;i<buf->getRawDataSize();++i)if(buf->getRawDataPtr()[i].r==191)++count;
 assert(count>500&&count<4096);assert(buf->get(0,0)->r==0);
 r.endRenderPass();std::cout<<"BASELINE_OK SoftGLRender rgba="<<int(c.r)<<","<<int(c.g)<<","<<int(c.b)<<","<<int(c.a)<<" depth="<<z<<" covered="<<count<<"\n";
}
