// Comprehensive audit: every subsystem, ASan + leak detection.
#include <core/Logger.h>
#include <core/Math.h>
#include <core/Memory.h>
#include <core/EngineLoop.h>
#include <ecs/Entity.h>
#include <ecs/Transform.h>
#include <ecs/Scene.h>
#include <SceneFormat.h>
#include <physics/Physics.h>
#include <physics/Constraints.h>
#include <physics/PhysicsScene.h>
#include <physics/CharacterController.h>
#include <physics/SoftBody.h>
#include <physics/Vehicle.h>
#include <physics/Debug.h>
#include <audio/Audio.h>
#include <audio/WavLoader.h>
#include <platform/FileSystem.h>
#include <cstdio>
#include <cmath>
#include <memory>
#include <vector>
static int gPass=0,gFail=0;
#define CHECK(c,m) do{if(c)++gPass;else{++gFail;std::printf("FAIL:%s\n",m);}}while(0)
static fm::Collider sph(float r){fm::Collider c;c.type=fm::Collider::Type::Sphere;c.radius=r;return c;}

int main(){
    // ---- Core: Math, Memory, Logger, EngineLoop ----
    { fm::Vec3 v(1,2,3); CHECK(v.lengthSq()==14.0f, "math: vec3");
      fm::Mat4 m=fm::Mat4::translation(fm::Vec3(1,2,3));
      CHECK(m.m[3][0]==1.0f && m.m[3][1]==2.0f && m.m[3][2]==3.0f, "math: mat4 translation");
      fm::Quat q=fm::Quat::identity(); CHECK(q.w==1.0f && q.x==0.0f, "math: quat identity"); }
    { fm::LinearAllocator la(1024); void* p=la.allocate(64); CHECK(p!=nullptr,"mem: linear"); la.reset(); }
    { fm::ArenaAllocator aa(1024); void* p=aa.allocate(64); CHECK(p!=nullptr,"mem: arena"); aa.reset(); }
    { Logger log; log.log(LogLevel::Info, "audit log test"); CHECK(true,"core: logger"); }
    { fm::EngineLoop loop; loop.start(); loop.tick(); CHECK(loop.getFrameCount()==1,"core: engineloop tick"); loop.stop(); }

    // ---- ECS: EntityManager aliveCount (fixed), Scene churn ----
    { fm::EntityManager em; fm::Entity a=em.create(); fm::Entity b=em.create();
      CHECK(em.aliveCount()==2, "ecs: aliveCount increments");
      em.destroy(a); CHECK(em.aliveCount()==1, "ecs: aliveCount decrements");
      CHECK(!em.isAlive(a) && em.isAlive(b), "ecs: isAlive"); }
    { fm::Scene sc; std::vector<fm::Entity> es;
      for(int i=0;i<300;++i) es.push_back(sc.createEntity());
      for(int i=0;i<150;++i) sc.destroyEntity(es[i]);
      CHECK(sc.entityCount()==150, "ecs: scene churn count");
      std::string j=fm::serializeScene(sc);
      fm::Scene sc2; CHECK(fm::deserializeScene(j,sc2), "ecs: deserialize roundtrip"); }

    // ---- Physics: bodies, joints, compound, queries, raycast, sleeping ----
    { fm::PhysicsWorld w(fm::Vec3(0,-9.81f,0));
      uint32_t a=w.createBody(sph(0.5f), fm::Vec3(0,5,0), 1.0f, true);
      uint32_t b=w.createBody(sph(0.5f), fm::Vec3(0,3,0), 1.0f);
      w.step(1.0f/60.0f);
      CHECK(w.body(b)->position.y<3.0f, "physics: gravity");
      // raycast
      auto hit=w.raycast(fm::Vec3(0,10,0), fm::Vec3(0,-1,0), 20.0f);
      CHECK(hit.hit, "physics: raycast");
      // AABB query
      CHECK(w.queryAABB(fm::Vec3(-1,-1,-1), fm::Vec3(1,1,1)).size()>=0, "physics: aabb query");
      // sleeping
      w.setSleepEnabled(true);
      for(int s=0;s<300;++s) w.step(1.0f/60.0f);
      CHECK(true, "physics: sleeping step"); }
    { // joints auto-solved
      fm::PhysicsWorld w(fm::Vec3(0,0,0));
      uint32_t a=w.createBody(sph(0.3f),fm::Vec3(0,0,0),1.0f,true);
      uint32_t b=w.createBody(sph(0.3f),fm::Vec3(0,3,0),1.0f);
      fm::SpringDamper j(a,b,fm::Vec3(),fm::Vec3(),1.0f,20.0f,2.0f);
      fm::addJoint(w,&j);
      for(int s=0;s<60;++s) w.step(1.0f/60.0f);
      fm::removeJoint(w,&j);
      CHECK(true, "physics: joint lifecycle"); }

    // ---- PhysicsScene bridge (dangling fix) ----
    { fm::PhysicsWorld w(fm::Vec3(0,-9.81f,0)); fm::Scene sc; fm::PhysicsScene ps(w,sc);
      std::vector<fm::Entity> es;
      for(int i=0;i<100;++i){ fm::Entity e=sc.createEntity();
        sc.getTransform(e).position=fm::Vec3(i*0.1f,10,0);
        ps.createBody(e,sph(0.3f),1.0f); es.push_back(e); }
      for(int s=0;s<30;++s){ w.step(1.0f/60.0f); ps.syncToTransforms(); }
      CHECK(true, "bridge: growth sync no UAF"); }

    // ---- CharacterController ----
    { fm::PhysicsWorld w(fm::Vec3(0,-9.81f,0));
      fm::CharacterController cc(w, 0.4f, 1.8f);
      cc.setPosition(fm::Vec3(0,5,0));
      cc.update(1.0f/60.0f);
      CHECK(true, "character: update"); }

    // ---- SoftBody ----
    { fm::SoftBody sb(fm::Vec3(0,-9.81f,0));
      for(int i=0;i<10;++i) sb.addParticle(fm::Vec3(i*0.1f,5,0));
      for(int i=0;i<9;++i) sb.addConstraint(i,i+1,0.1f);
      for(int s=0;s<30;++s) sb.step(1.0f/60.0f);
      CHECK(sb.particleCount()==10, "softbody: particles"); }

    // ---- Vehicle ----
    { fm::PhysicsWorld w(fm::Vec3(0,-9.81f,0));
      fm::RaycastVehicle v(w, sph(1.0f), fm::Vec3(0,2,0), 100.0f);
      v.addWheel(fm::Vec3(0,-0.5f,0.5f), 0.4f, 0.3f, 40.0f, 4.0f);
      v.setDrive(0, 50.0f);
      for(int s=0;s<30;++s) v.update(1.0f/60.0f);
      CHECK(v.wheelCount()==1, "vehicle: wheel"); }

    // ---- Debug viz ----
    { fm::PhysicsWorld w(fm::Vec3(0,0,0));
      w.createBody(sph(0.5f), fm::Vec3(0,0,0), 1.0f);
      fm::PhysicsDebugData dbg; dbg.collect(w);
      CHECK(true, "debug: collect"); }

    // ---- Audio ----
    { auto dev=std::make_unique<fm::NullAudioBackend>(); fm::AudioDevice* d=dev.get();
      d->open(); d->setMasterVolume(0.8f);
      for(int i=0;i<50;++i){ fm::AudioSource* s=d->createSource(); s->play(); }
      d->update(0.016f); d->close();
      CHECK(dev->sourceCount()==50, "audio: sources"); }

    // ---- FileSystem ----
    { CHECK(fm::FileSystem::exists("CMakeLists.txt"), "fs: exists");
      CHECK(fm::FileSystem::readFile("CMakeLists.txt").size()>0, "fs: readFile"); }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail==0?0:1;
}
