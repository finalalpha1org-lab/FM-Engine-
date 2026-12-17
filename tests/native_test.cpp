// FM Native test: GameObject/GameComponent/GameScene lifecycle + physics.
#include <scripting/Native.h>
#include <cstdio>
#include <cmath>
static int gPass=0,gFail=0;
#define CHECK(c,m) do{if(c)++gPass;else{++gFail;std::printf("FAIL:%s\n",m);}}while(0)
static fm::Collider sph(float r){fm::Collider c;c.type=fm::Collider::Type::Sphere;c.radius=r;return c;}

// A test component that tracks its lifecycle.
int gDestroyCount=0;
struct Counter : public fm::GameComponent {
    int starts=0, updates=0, fixedUpdates=0, destroys=0;
    void onStart(fm::GameScene&) override { ++starts; }
    void onUpdate(fm::GameScene&, float) override { ++updates; }
    void onFixedUpdate(fm::GameScene&, float) override { ++fixedUpdates; }
    void onDestroy(fm::GameScene&) override { ++destroys; ++gDestroyCount; }
};

struct Mover : public fm::GameComponent {
    fm::Vec3 dir{1,0,0};
    void onFixedUpdate(fm::GameScene& scene, float dt) override {
        fm::GameObject* go = owner(); if (go) go->applyForce(dir * 10.0f);
    }
};

int main(){
    { // 1. Create object, add component, start, update, destroy
        fm::GameScene scene;
        auto* go = scene.createGameObject("player");
        CHECK(go && go->name()=="player", "native: create named object");
        CHECK(scene.objectCount()==1, "native: object count");
        auto* c = go->addComponent<Counter>();
        CHECK(c && c->owner()==go, "native: add component + owner");
        CHECK(go->componentCount()==1, "native: component count");
        CHECK(go->getComponent<Counter>()==c, "native: get component");
        scene.start();
        CHECK(c->starts==1, "native: onStart called");
        scene.update(0.016f);
        CHECK(c->updates==1, "native: onUpdate called");
        scene.fixedUpdate(1.0f/60.0f);
        CHECK(c->fixedUpdates==1, "native: onFixedUpdate called");
        scene.destroy(go);
        CHECK(gDestroyCount==1, "native: onDestroy called");
        gDestroyCount = 0;  // reset for next test
        CHECK(scene.objectCount()==0, "native: object destroyed");
        CHECK(scene.getNode("player")==nullptr, "native: name lookup cleared");
    }
    { // 2. Physics object: force moves it, transform syncs back
        fm::GameScene scene;
        auto* go = scene.createPhysicsObject("box", sph(0.5f), 1.0f);
        CHECK(go->hasPhysics(), "native: physics object has body");
        auto* m = go->addComponent<Mover>();
        (void)m;
        scene.start();
        for(int i=0;i<10;++i) scene.fixedUpdate(1.0f/60.0f);
        scene.update(0.016f);
        // box should have moved in +x direction
        CHECK(go->position().x > 0.0f, "native: force moves physics object");
        // transform synced back to ECS
        CHECK(scene.scene().getTransform(go->entity()).position.x > 0.0f,
              "native: transform synced from physics");
    }
    { // 3. Velocity + impulse
        fm::GameScene scene;
        auto* go = scene.createPhysicsObject("b", sph(0.5f), 2.0f);
        go->setVelocity(fm::Vec3(5,0,0));
        CHECK(go->velocity().x==5.0f, "native: set/get velocity");
        go->applyImpulse(fm::Vec3(10,0,0));
        CHECK(go->velocity().x==10.0f, "native: impulse (v += imp*invMass = 10*0.5=5, 5+5=10)");
    }
    { // 4. destroyByName
        fm::GameScene scene;
        scene.createGameObject("a");
        scene.createGameObject("b");
        CHECK(scene.objectCount()==2, "native: two objects");
        CHECK(scene.destroyByName("a"), "native: destroyByName found");
        CHECK(scene.objectCount()==1, "native: one object left");
        CHECK(scene.getNode("a")==nullptr, "native: a gone");
        CHECK(scene.getNode("b")!=nullptr, "native: b remains");
        CHECK(!scene.destroyByName("nonexistent"), "native: destroyByName missing");
    }
    { // 5. Multiple components on one object
        fm::GameScene scene;
        auto* go = scene.createGameObject("multi");
        go->addComponent<Counter>();
        go->addComponent<Mover>();
        CHECK(go->componentCount()==2, "native: two components");
        CHECK(go->getComponent<Counter>()!=nullptr, "native: get Counter");
        CHECK(go->getComponent<Mover>()!=nullptr, "native: get Mover");
        scene.destroy(go);
        CHECK(scene.objectCount()==0, "native: multi destroyed");
    }
    { // 6. No physics object: velocity/force are safe no-ops
        fm::GameScene scene;
        auto* go = scene.createGameObject("nop");
        go->setVelocity(fm::Vec3(1,2,3));  // should not crash
        go->applyForce(fm::Vec3(1,2,3));  // should not crash
        CHECK(!go->hasPhysics(), "native: no physics, safe no-ops");
    }
    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail==0?0:1;
}
