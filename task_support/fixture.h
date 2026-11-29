#pragma once
#include "ofbx.h"
#include <fstream>
#include <iterator>
#include <vector>
#include <stdexcept>
inline ofbx::IScene* load_fixture(){std::ifstream f("task_support/progressive.fbx",std::ios::binary);std::vector<char>b((std::istreambuf_iterator<char>(f)),{});if(b.empty())throw std::runtime_error("fixture missing");auto s=ofbx::load((const ofbx::u8*)b.data(),b.size(),0);if(!s)throw std::runtime_error(ofbx::getError());return s;}
