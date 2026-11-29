#pragma once
#include "dragonBones/DragonBonesHeaders.h"
#include <vector>
#include <string>
#include <functional>
namespace headless {
using namespace dragonBones;
struct Proxy: IArmatureProxy {
 Armature* value=nullptr;std::vector<std::string> events;
 bool hasDBEventListener(const std::string&)const override{return true;}
 void dispatchDBEvent(const std::string&t,EventObject*e)override{events.push_back(t+":"+e->name);}
 void addDBEventListener(const std::string&,const std::function<void(EventObject*)>&)override{}
 void removeDBEventListener(const std::string&,const std::function<void(EventObject*)>&)override{}
 void dbInit(Armature*a)override{value=a;}void dbClear()override{value=nullptr;}void dbUpdate()override{}
 void dispose(bool)override{if(value)value->dispose();}
 Armature*getArmature()const override{return value;}
 Animation*getAnimation()const override{return value?value->getAnimation():nullptr;}
};
class CpuSlot:public Slot {
 BIND_CLASS_TYPE_A(CpuSlot);
 public:int meshUpdates=0;std::vector<float> lastDeform;
 protected:
 void _initDisplay(void*,bool)override{}void _disposeDisplay(void*,bool)override{}
 void _onUpdateDisplay()override{}void _addDisplay()override{}void _replaceDisplay(void*,bool)override{}void _removeDisplay()override{}
 void _updateZOrder()override{}void _updateFrame()override{}
 void _updateMesh()override{++meshUpdates;if(_deformVertices)lastDeform=_deformVertices->vertices;}
 void _updateTransform()override{}void _identityTransform()override{}void _updateVisible()override{}void _updateBlendMode()override{}void _updateColor()override{}
};
class Texture: public TextureData { BIND_CLASS_TYPE_A(Texture); };
class Atlas: public TextureAtlasData { BIND_CLASS_TYPE_A(Atlas);public:TextureData* createTexture()const override{return BaseObject::borrowObject<Texture>();} };
struct Factory:BaseFactory {
 Proxy manager;DragonBones runtime;mutable std::vector<Proxy*> proxies;
 Factory():runtime(&manager){_dragonBones=&runtime;}
 ~Factory(){clear(true);for(auto p:proxies)delete p;}
 protected:
 TextureAtlasData*_buildTextureAtlasData(TextureAtlasData*a,void*)const override{return a?a:BaseObject::borrowObject<Atlas>();}
 Armature*_buildArmature(const BuildArmaturePackage&p)const override{
  auto a=BaseObject::borrowObject<Armature>();auto proxy=new Proxy;proxies.push_back(proxy);a->init(p.armature,proxy,proxy,_dragonBones);return a;
 }
 Slot*_buildSlot(const BuildArmaturePackage&,const SlotData*d,Armature*a)const override{
  auto s=BaseObject::borrowObject<CpuSlot>();s->init(d,a,reinterpret_cast<void*>(1),reinterpret_cast<void*>(2));return s;
 }
};
}
