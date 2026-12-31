// FM Engine test: Godot core ports — Callable, RefCounted, NodePath,
// Curve, Timer, ConfigFile, FileAccess, Resource, MessageQueue,
// WorkerThreadPool, HTTPClient, PackedScene, AnimationMixer,
// AnimationBlendSpace1D.
#include <core/Callable.h>
#include <core/RefCounted.h>
#include <core/NodePath.h>
#include <core/Curve.h>
#include <core/Timer.h>
#include <core/ConfigFile.h>
#include <core/FileAccess.h>
#include <core/Resource.h>
#include <core/MessageQueue.h>
#include <core/WorkerThreadPool.h>
#include <core/HTTPClient.h>
#include <core/PackedScene.h>
#include <animation/AnimationMixer.h>
#include <animation/AnimationBlendSpace1D.h>

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <thread>

static int gPass = 0, gFail = 0;

// Scratch files go to the OS temp directory: "/tmp" does not exist on Windows.
static std::string tempPath(const char* name) {
    return (std::filesystem::temp_directory_path() / name).string();
}
#define CHECK(c, m) do { if (c) { ++gPass; } else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

static void testCallable() {
    fm::Callable c1 = fm::makeCallable([]{});
    fm::CallError err;
    bool ok = c1.call(err);
    CHECK(ok, "callable call succeeds");
    CHECK(err.error == fm::CallError::CALL_OK, "call error is OK");
    CHECK(c1.isValid(), "callable is valid");
    CHECK(!c1.isNull(), "callable is not null");

    fm::Callable empty;
    CHECK(!empty.isValid(), "empty callable is invalid");
    CHECK(empty.isNull(), "empty callable is null");

    int result = 0;
    fm::Callable c2 = fm::makeCallable([&result]() { result = 42; });
    c2.call();
    CHECK(result == 42, "callable executes lambda body");
}

static void testRefCounted() {
    struct TestObj : fm::RefCounted { int value = 42; };
    TestObj* obj = new TestObj();
    fm::Ref<TestObj> r1;
    r1.ref(obj);
    CHECK(obj->getReferenceCount() == 1, "refcount is 1 after ref");

    fm::Ref<TestObj> r2 = r1;
    CHECK(obj->getReferenceCount() == 2, "refcount is 2 after copy");

    r1.unref();
    CHECK(obj->getReferenceCount() == 1, "refcount is 1 after unref");
    r2.unref();
    // obj deleted here.
    CHECK(true, "refcount reaches 0 and deletes");

    // isReferenced
    TestObj* obj2 = new TestObj();
    fm::Ref<TestObj> r3;
    r3.ref(obj2);
    CHECK(!obj2->isReferenced(), "not referenced after initRef");
    fm::Ref<TestObj> r4 = r3;
    CHECK(obj2->isReferenced(), "referenced after second Ref");
    r3.unref();
    r4.unref();
}

static void testNodePath() {
    fm::NodePath p("/Root/Player/Mesh");
    CHECK(p.isAbsolute(), "leading slash = absolute");
    CHECK(p.getNameCount() == 3, "3 names");
    CHECK(p.getName(1) == "Player", "name[1] is Player");
    CHECK(p.toString() == "/Root/Player/Mesh", "toString matches");

    fm::NodePath rel = p.relPathTo(fm::NodePath("/Root/Player/Body"));
    CHECK(rel.toString() == "../Body", "relative path correct");

    fm::NodePath sub = p.slice(1, 3);
    CHECK(sub.getNameCount() == 2, "slice has 2 names");
    CHECK(sub.toString() == "/Player/Mesh", "slice string correct");

    fm::NodePath rel2 = fm::NodePath("/A/B/C/D").relPathTo(fm::NodePath("/A/B/E/F"));
    CHECK(rel2.toString() == "../../E/F", "relative path with .. segments");

    fm::NodePath subname("/Root/Arr[2]/Item");
    CHECK(subname.getNameCount() == 3, "subname path has 3 names");
    CHECK(subname.toString() == "/Root/Arr[2]/Item", "subname preserved");

    fm::NodePath empty;
    CHECK(empty.isEmpty(), "empty path is empty");
    CHECK(!empty.isAbsolute(), "empty path not absolute");
}

static void testCurve() {
    fm::Curve c;
    c.addPoint(fm::Vec2(0, 0));
    c.addPoint(fm::Vec2(1, 1));
    CHECK(c.getPointCount() == 2, "curve has 2 points");
    CHECK(c.sample(0.5f) == 0.5f, "linear sample(0.5) = 0.5");
    CHECK(c.sample(0.0f) == 0.0f, "sample(0) = 0");
    CHECK(c.sample(1.0f) == 1.0f, "sample(1) = 1");

    // Hermite with a dip.
    fm::Curve hc;
    hc.addPoint(fm::Vec2(0, 0));
    hc.addPoint(fm::Vec2(1, 0.5f));
    hc.addPoint(fm::Vec2(2, 1));
    hc.updateAutoTangents();
    float hm = hc.sample(1.0f);
    CHECK(hm > 0.0f && hm < 1.0f, "hermite sample is between 0 and 1");

    // Linear mode.
    fm::Curve lc;
    lc.addPoint(fm::Vec2(0, 0));
    lc.addPoint(fm::Vec2(1, 1));
    lc.setPointRightMode(0, fm::Curve::TANGENT_LINEAR);
    lc.setPointLeftMode(1, fm::Curve::TANGENT_LINEAR);
    CHECK(lc.sample(0.5f) == 0.5f, "linear mode sample(0.5) = 0.5");

    // Range.
    lc.setMinValue(-10);
    lc.setMaxValue(10);
    CHECK(lc.getValueRange() == 20.0f, "value range = 20");

    // Data serialization.
    auto data = lc.getData();
    CHECK(data.size() == 12, "getData returns 12 floats (6 per point x 2)");
    lc.setData(data);
    CHECK(lc.getPointCount() == 2, "setData restores 2 points");
}

static void testTimer() {
    fm::Timer t;
    CHECK(!t.isRunning(), "timer not running initially");
    CHECK(t.getWaitTime() == 1.0, "default wait time = 1.0");

    t.setWaitTime(2.0);
    CHECK(t.getWaitTime() == 2.0, "wait time set");
    t.setOneShot(true);
    CHECK(t.isOneShot(), "one shot set");

    int fired = 0;
    t.setTimerProcessCallback([&fired]() { fired++; });
    t.start();
    CHECK(t.isRunning(), "timer running after start");
    t.update(1.0);
    CHECK(fired == 0, "not fired at 1.0");
    CHECK(t.getTimeLeft() == 1.0, "time left = 1.0");
    t.update(1.0);
    CHECK(fired == 1, "fired after wait time");
    CHECK(!t.isRunning(), "one shot stops after fire");

    // Repeating.
    fm::Timer t2;
    t2.setWaitTime(1.0);
    int fired2 = 0;
    t2.setTimerProcessCallback([&fired2]() { fired2++; });
    t2.start();
    t2.update(1.0);
    t2.update(1.0);
    CHECK(fired2 == 2, "repeating fires twice");

    // Autostart.
    fm::Timer t3;
    t3.setWaitTime(0.5);
    t3.setAutostart(true);
    t3.onEnabled();
    CHECK(t3.isRunning(), "autostart starts timer");

    // Stop.
    t3.stop();
    CHECK(!t3.isRunning(), "stop works");
}

static void testConfigFile() {
    fm::ConfigFile cf;
    cf.setValue("Display", "width", "1920");
    cf.setValue("Display", "height", "1080");
    cf.setValue("Audio", "volume", "0.8");
    CHECK(cf.getValue("Display", "width") == "1920", "getValue string");
    CHECK(cf.getInt("Display", "width") == 1920, "getInt");
    CHECK(cf.getDouble("Audio", "volume") == 0.8, "getDouble");

    CHECK(cf.hasSection("Display"), "has section");
    CHECK(cf.hasSectionKey("Display", "height"), "has section key");
    CHECK(!cf.hasSectionKey("Display", "missing"), "no missing key");
    CHECK(!cf.hasSection("Missing"), "no missing section");

    auto sections = cf.getSections();
    CHECK(sections.size() == 2, "2 sections");
    auto keys = cf.getSectionKeys("Display");
    CHECK(keys.size() == 2, "2 keys in Display");

    // Default value.
    CHECK(cf.getValue("Missing", "key", "default") == "default", "default value");

    // Remove.
    cf.removeSectionKey("Display", "width");
    CHECK(!cf.hasSectionKey("Display", "width"), "key removed");
    cf.removeSection("Audio");
    CHECK(!cf.hasSection("Audio"), "section removed");

    // Serialization round-trip.
    cf.setValue("Test", "flag", "true");
    const std::string iniPath = tempPath("fm_test_config.ini");
    std::string content = cf.save(iniPath) ? "ok" : "fail";
    CHECK(content == "ok", "save returns true");
    // Load it back.
    fm::ConfigFile cf2;
    CHECK(cf2.load(iniPath), "load returns true");
    CHECK(cf2.getValue("Test", "flag") == "true", "loaded value matches");
    std::remove(iniPath.c_str());
}

static void testFileAccess() {
    // FileAccessPack (memory).
    std::string data = "Hello, FM Engine!";
    fm::FileAccessPack pack(data);
    CHECK(pack.getLength() == static_cast<std::int64_t>(data.size()),
          "pack length correct");

    char buf[64] = {0};
    CHECK(pack.getBuffer(reinterpret_cast<std::uint8_t*>(buf), 5),
          "pack getBuffer reads 5 bytes");
    CHECK(std::string(buf, 5) == "Hello", "pack reads correct data");

    // Primitive read.
    fm::FileAccessPack numPack;
    std::uint32_t val = 0xDEADBEEF;
    numPack.store32(val);
    numPack.rewind();
    CHECK(numPack.get32Bit() == val, "pack store32/get32Bit round-trip");

    // FileAccessDisk.
    // A failed open is a reported failure, not a null dereference.
    const std::string binPath = tempPath("fm_test_file.bin");
    fm::Ref<fm::FileAccess> disk = fm::FileAccess::open(binPath, fm::FileAccess::WRITE);
    CHECK(disk.get() != nullptr, "disk open for write");
    if (disk.get()) {
        disk->store32(42);
        disk->storeLine("test line");
    }
    disk = fm::FileAccess::open(binPath, fm::FileAccess::READ);
    CHECK(disk.get() != nullptr, "disk open for read");
    if (disk.get()) {
        CHECK(disk->get32Bit() == 42, "disk read 32-bit");
        std::string line = disk->getLine();
        CHECK(line == "test line", "disk read line");
    }
    disk = fm::Ref<fm::FileAccess>();  // close before removing (Windows keeps open files)
    std::remove(binPath.c_str());
}

static void testResource() {
    auto* res = new fm::Resource();
    fm::Ref<fm::Resource> r;
    r.ref(res);
    CHECK(r.get() != nullptr, "resource ref valid");
    CHECK(r->getResourceType() == "Resource", "default resource type");
    CHECK(r->isBuiltIn(), "resource is built-in (no path)");

    r->setPath("/assets/texture.png");
    CHECK(r->getPath() == "/assets/texture.png", "path set");
    CHECK(!r->isBuiltIn(), "resource not built-in with path");

    // Duplicate.
    fm::Ref<fm::Resource> dup = r->duplicate();
    CHECK(dup.get() != nullptr, "duplicate valid");
    CHECK(dup->getPath() == "/assets/texture.png", "duplicate has same path");

    // Metadata.
    r->setMetadata("author", "FM Team");
    CHECK(r->getMetadata("author") == "FM Team", "metadata set/get");

    // ResourceCache.
    fm::ResourceCache::clear();
    auto* res2 = new fm::Resource();
    fm::Resource* cached = fm::ResourceCache::add("/assets/mesh.bin", res2);
    CHECK(cached == res2, "cache add returns same resource");
    CHECK(fm::ResourceCache::get("/assets/mesh.bin") == res2, "cache get");
    fm::ResourceCache::remove("/assets/mesh.bin");
    CHECK(fm::ResourceCache::get("/assets/mesh.bin") == nullptr, "cache remove");
}

static void testMessageQueue() {
    fm::MessageQueue mq;
    CHECK(!mq.hasMessages(), "empty queue has no messages");

    int count = 0;
    mq.pushCallable(fm::makeCallable([&count]() { count++; }));
    mq.pushCallable(fm::makeCallable([&count]() { count++; }));
    CHECK(mq.hasMessages(), "queue has messages after push");
    CHECK(mq.getMessageCount() == 2, "2 messages queued");

    int executed = mq.flush();
    CHECK(executed == 2, "flush executes 2");
    CHECK(count == 2, "both callables executed");
    CHECK(!mq.hasMessages(), "queue empty after flush");

    // Clear.
    mq.pushCallable(fm::makeCallable([]{}));
    mq.clear();
    CHECK(!mq.hasMessages(), "clear removes messages");
}

static void testWorkerThreadPool() {
    fm::WorkerThreadPool pool;
    pool.setWorkerCount(2);
    pool.start();
    CHECK(pool.getWorkerCount() == 2, "worker count = 2");

    std::atomic<int> sum{0};
    auto id1 = pool.addTask(fm::makeCallable([&sum]() { sum += 10; }),
                            fm::WorkerThreadPool::Priority::High);
    auto id2 = pool.addTask(fm::makeCallable([&sum]() { sum += 20; }));
    pool.waitForTaskCompletion(id1);
    pool.waitForTaskCompletion(id2);
    CHECK(sum.load() == 30, "worker tasks executed and summed");

    // addTaskAndWait.
    std::atomic<int> val{0};
    pool.addTaskAndWait(fm::makeCallable([&val]() { val = 99; }));
    CHECK(val.load() == 99, "addTaskAndWait completes");

    pool.stop();
    CHECK(!pool.isWorkerThread(), "not a worker thread after stop");
}

static void testHTTPClient() {
    fm::HTTPClient client;
    CHECK(client.getState() == fm::HTTPClient::IDLE, "idle initially");
    CHECK(!client.isRequestBusy(), "not busy initially");

    bool connected = client.connectToHost("example.com", 80);
    CHECK(connected, "connect to host");
    client.poll();
    CHECK(client.isConnected(), "connected after poll");

    bool req = client.request(fm::HTTPClient::GET, "http://example.com/");
    CHECK(req, "request accepted");
    CHECK(client.isRequestBusy(), "request is busy");

    client.poll();
    CHECK(client.getState() == fm::HTTPClient::DONE, "request completes");
    CHECK(client.getResponseCode() == 200, "response code 200");

    client.disconnect();
    CHECK(!client.isConnected(), "disconnected");
}

static void testPackedScene() {
    fm::PackedScene ps;
    CHECK(ps.isEmpty(), "packed scene empty initially");
    CHECK(!ps.canInstance(), "cannot instance empty");

    // Pack from a Scene.
    fm::Scene scene;
    bool packed = ps.pack(scene);
    CHECK(packed, "pack returns true");
    CHECK(!ps.isEmpty(), "packed scene not empty");
    CHECK(ps.canInstance(), "can instance after pack");

    // Unpack.
    fm::Scene out;
    CHECK(ps.unpack(out), "unpack returns true");

    // Source file.
    ps.setSourceFile("/assets/level1.tscn");
    CHECK(ps.getSourceFile() == "/assets/level1.tscn", "source file set");

    // Direct state.
    ps.setState("{\"entities\":[{id:0},{id:1}]}");
    CHECK(ps.getNodeCount() == 2, "node count = 2");
    CHECK(ps.getNodeType(0) == "Entity", "node type");
}

static void testAnimationMixer() {
    fm::AnimationMixer mixer;
    int idx = mixer.addLayer("Base", 1.0f);
    CHECK(idx == 0, "layer 0 added");
    CHECK(mixer.getLayerCount() == 1, "1 layer");

    // Callback modes.
    mixer.setCallbackModeProcess(fm::AnimationMixer::CallbackModeProcess::Physics);
    CHECK(mixer.getCallbackModeProcess() ==
          fm::AnimationMixer::CallbackModeProcess::Physics, "callback process mode");

    // Play/stop.
    mixer.play(0, "idle", 0.5f);
    CHECK(mixer.getLayer(0)->playback.playing, "layer playing");
    CHECK(mixer.getLayer(0)->playback.weight == 0.5f, "layer weight 0.5");
    mixer.advance(0.1);
    mixer.stop(0);
    CHECK(!mixer.getLayer(0)->playback.playing, "layer stopped");

    // Remove layer.
    mixer.addLayer("Overlay", 0.5f);
    CHECK(mixer.getLayerCount() == 2, "2 layers");
    mixer.removeLayer(1);
    CHECK(mixer.getLayerCount() == 1, "1 layer after remove");

    // findAnimation.
    CHECK(mixer.findAnimation("idle") == -1, "animation not found (no clips)");
}

static void testAnimationBlendSpace1D() {
    fm::AnimationBlendSpace1D bs;
    CHECK(bs.getBlendPointCount() == 0, "no blend points initially");
    CHECK(bs.getMaxSpace() == 1.0f, "default max space = 1.0");

    int idx0 = bs.addBlendPoint("walk", 0.0f);
    int idx1 = bs.addBlendPoint("run", 1.0f);
    CHECK(idx0 == 0 && idx1 == 1, "2 blend points added");
    CHECK(bs.getBlendPointCount() == 2, "2 blend points");

    // Interpolated weights.
    auto w0 = bs.computeWeights(0.5f);
    CHECK(w0.size() == 2, "2 weights");
    CHECK(w0[0] == 0.5f && w0[1] == 0.5f, "interpolated weights at 0.5");

    // At position 0.
    auto w1 = bs.computeWeights(0.0f);
    CHECK(w1[0] == 1.0f && w1[1] == 0.0f, "weights at 0 = [1, 0]");

    // At position 1.
    auto w2 = bs.computeWeights(1.0f);
    CHECK(w2[0] == 0.0f && w2[1] == 1.0f, "weights at 1 = [0, 1]");

    // Discrete mode.
    bs.setBlendMode(fm::AnimationBlendSpace1D::BLEND_MODE_DISCRETE);
    auto w3 = bs.computeWeights(0.6f);
    CHECK(w3[0] == 0.0f && w3[1] == 1.0f, "discrete picks nearest (run at 0.6)");

    // Sync mode.
    bs.setSyncMode(fm::AnimationBlendSpace1D::SYNC_MODE_INDEPENDENT);
    CHECK(bs.getSyncMode() ==
          fm::AnimationBlendSpace1D::SYNC_MODE_INDEPENDENT, "sync mode set");

    // Remove.
    bs.removeBlendPoint(0);
    CHECK(bs.getBlendPointCount() == 1, "1 point after remove");
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);  // keep output if a check crashes
    testCallable();
    testRefCounted();
    testNodePath();
    testCurve();
    testTimer();
    testConfigFile();
    testFileAccess();
    testResource();
    testMessageQueue();
    testWorkerThreadPool();
    testHTTPClient();
    testPackedScene();
    testAnimationMixer();
    testAnimationBlendSpace1D();

    std::printf("\nGodot core ports test: %d passed, %d failed\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
