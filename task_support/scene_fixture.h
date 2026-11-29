#pragma once
#include "Render/Software/RendererSoft.h"
#include "Render/Software/ShaderProgramSoft.h"
#include <atomic>
#include <iostream>
using namespace SoftGL;
static std::atomic<unsigned> calls{0};
class SolidShader:public ShaderSoft {
 bool vertex_;
 glm::vec4 *attributes_=nullptr,*varyings_=nullptr;
 std::vector<std::string> defines_;
 std::vector<UniformDesc> uniforms_;
 public:
 explicit SolidShader(bool vertex):vertex_(vertex){}
 void shaderMain() override {
  if(vertex_){gl->Position=*attributes_;*varyings_=glm::vec4(1,.25f,0,1);}
  else {gl->FragColor=*varyings_;++calls;}
 }
 void bindDefines(void*) override {}
 void bindBuiltin(void *p) override {gl=static_cast<ShaderBuiltin*>(p);}
 void bindShaderAttributes(void*p) override {attributes_=static_cast<glm::vec4*>(p);}
 void bindShaderUniforms(void*) override {}
 void bindShaderVaryings(void*p) override {varyings_=static_cast<glm::vec4*>(p);}
 size_t getShaderUniformsSize() override {return 16;}
 size_t getShaderVaryingsSize() override {return sizeof(glm::vec4);}
 std::vector<std::string>& getDefines() override {return defines_;}
 std::vector<UniformDesc>& getUniformsDesc() override {return uniforms_;}
 std::shared_ptr<ShaderSoft> clone() override {return std::make_shared<SolidShader>(*this);}
};
