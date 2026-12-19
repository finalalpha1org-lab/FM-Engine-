// ============================================================================
// FM Engine — Event System Test (Step 27f)
// ----------------------------------------------------------------------------
// Tests the EventDispatcher: subscription, type-safe publishing,
// unsubscription, handler counting, and common engine events.
// ============================================================================

#include "core/EventSystem.h"

#include <cstdio>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

// ---- Custom test event ----
struct MyEvent : public fm::Event {
    int value = 0;
    std::string name;
};

// ---- Subscribe / Publish ----

static void test_subscribe_publish() {
    SECTION("Subscribe & Publish");
    fm::EventDispatcher dispatcher;

    int received = 0;
    std::string receivedName;
    dispatcher.subscribe<MyEvent>(
        [&](const MyEvent& e) { received = e.value; receivedName = e.name; });

    MyEvent event;
    event.value = 42;
    event.name = "test";
    dispatcher.publish(event);

    CHECK(received == 42, "Handler received event value");
    CHECK(receivedName == "test", "Handler received event name");
}

static void test_multiple_handlers() {
    SECTION("Multiple Handlers");
    fm::EventDispatcher dispatcher;

    int countA = 0, countB = 0;
    dispatcher.subscribe<MyEvent>(
        [&](const MyEvent&) { ++countA; });
    dispatcher.subscribe<MyEvent>(
        [&](const MyEvent&) { ++countB; });

    MyEvent event;
    event.value = 1;
    dispatcher.publish(event);

    CHECK(countA == 1, "Handler A called once");
    CHECK(countB == 1, "Handler B called once");
    CHECK(dispatcher.handlerCount<MyEvent>() == 2, "2 handlers registered");
}

static void test_multiple_event_types() {
    SECTION("Multiple Event Types");
    fm::EventDispatcher dispatcher;

    int intVal = 0, strVal = 0;
    dispatcher.subscribe<MyEvent>(
        [&](const MyEvent& e) { intVal = e.value; });
    dispatcher.subscribe<fm::KeyPressedEvent>(
        [&](const fm::KeyPressedEvent& e) { strVal = static_cast<int>(e.key); });

    MyEvent myEv;
    myEv.value = 99;
    dispatcher.publish(myEv);

    fm::KeyPressedEvent keyEv;
    keyEv.key = fm::KeyCode::KeyB;
    dispatcher.publish(keyEv);

    CHECK(intVal == 99, "MyEvent handler received value");
    CHECK(strVal == static_cast<int>(fm::KeyCode::KeyB), "KeyPressedEvent handler received key");
    CHECK(dispatcher.subscribedEventTypes() == 2, "2 event types subscribed");
}

// ---- Unsubscribe ----

static void test_unsubscribe() {
    SECTION("Unsubscribe");
    fm::EventDispatcher dispatcher;

    int count = 0;
    std::size_t token = dispatcher.subscribe<MyEvent>(
        [&](const MyEvent&) { ++count; });

    MyEvent event;
    dispatcher.publish(event);
    CHECK(count == 1, "Handler called before unsubscribe");

    bool removed = dispatcher.unsubscribe(token);
    CHECK(removed, "Unsubscribe returns true");

    dispatcher.publish(event);
    CHECK(count == 1, "Handler not called after unsubscribe");
    CHECK(dispatcher.handlerCount<MyEvent>() == 0, "0 handlers after unsubscribe");
}

static void test_unsubscribe_nonexistent() {
    SECTION("Unsubscribe Nonexistent Token");
    fm::EventDispatcher dispatcher;
    bool removed = dispatcher.unsubscribe(99999);
    CHECK(!removed, "Unsubscribe nonexistent token returns false");
}

static void test_unsubscribe_all() {
    SECTION("Unsubscribe All");
    fm::EventDispatcher dispatcher;

    int countA = 0, countB = 0;
    dispatcher.subscribe<MyEvent>([&](const MyEvent&) { ++countA; });
    dispatcher.subscribe<MyEvent>([&](const MyEvent&) { ++countB; });

    CHECK(dispatcher.handlerCount<MyEvent>() == 2, "2 handlers before unsubscribeAll");
    dispatcher.unsubscribeAll<MyEvent>();
    CHECK(dispatcher.handlerCount<MyEvent>() == 0, "0 handlers after unsubscribeAll");

    MyEvent event;
    dispatcher.publish(event);
    CHECK(countA == 0 && countB == 0, "No handlers called after unsubscribeAll");
}

static void test_clear() {
    SECTION("Clear");
    fm::EventDispatcher dispatcher;

    dispatcher.subscribe<MyEvent>([](const MyEvent&) {});
    dispatcher.subscribe<fm::KeyPressedEvent>([](const fm::KeyPressedEvent&) {});
    CHECK(dispatcher.totalHandlerCount() == 2, "2 handlers total before clear");

    dispatcher.clear();
    CHECK(dispatcher.totalHandlerCount() == 0, "0 handlers after clear");
    CHECK(dispatcher.subscribedEventTypes() == 0, "0 event types after clear");
}

// ---- Member function subscription ----

struct TestSubscriber {
    int value = 0;
    void onEvent(const MyEvent& e) { value = e.value; }
    void onKey(const fm::KeyPressedEvent& e) { value = static_cast<int>(e.key); }
};

static void test_member_function_subscription() {
    SECTION("Member Function Subscription");
    fm::EventDispatcher dispatcher;
    TestSubscriber sub;

    dispatcher.subscribe<MyEvent>(&sub, &TestSubscriber::onEvent);

    MyEvent event;
    event.value = 77;
    dispatcher.publish(event);
    CHECK(sub.value == 77, "Member function handler called");
}

// ---- Handler added during dispatch ----

static void test_handler_during_dispatch() {
    SECTION("Handler Added During Dispatch");
    fm::EventDispatcher dispatcher;

    int count = 0;
    bool added = false;
    dispatcher.subscribe<MyEvent>([&](const MyEvent&) {
        ++count;
        if (!added) {
            added = true;
            dispatcher.subscribe<MyEvent>([&](const MyEvent&) { ++count; });
        }
    });

    MyEvent event;
    dispatcher.publish(event);
    CHECK(count == 1, "Original handler called, new one not called this frame");

    dispatcher.publish(event);
    CHECK(count == 3, "Both handlers called on next publish");
}

// ---- Counting ----

static void test_counting() {
    SECTION("Counting");
    fm::EventDispatcher dispatcher;

    CHECK(dispatcher.handlerCount<MyEvent>() == 0, "No handlers initially");
    CHECK(dispatcher.totalHandlerCount() == 0, "No total handlers initially");
    CHECK(dispatcher.subscribedEventTypes() == 0, "No subscribed types initially");

    dispatcher.subscribe<MyEvent>([](const MyEvent&) {});
    dispatcher.subscribe<MyEvent>([](const MyEvent&) {});
    dispatcher.subscribe<fm::MouseMovedEvent>([](const fm::MouseMovedEvent&) {});

    CHECK(dispatcher.handlerCount<MyEvent>() == 2, "2 MyEvent handlers");
    CHECK(dispatcher.handlerCount<fm::MouseMovedEvent>() == 1, "1 MouseMovedEvent handler");
    CHECK(dispatcher.handlerCount<fm::KeyPressedEvent>() == 0, "0 KeyPressedEvent handlers");
    CHECK(dispatcher.totalHandlerCount() == 3, "3 total handlers");
    CHECK(dispatcher.subscribedEventTypes() == 2, "2 subscribed event types");
}

// ---- Publish with no handlers ----

static void test_publish_no_handlers() {
    SECTION("Publish No Handlers");
    fm::EventDispatcher dispatcher;

    MyEvent event;
    event.value = 123;
    // Should not crash.
    dispatcher.publish(event);
    CHECK(true, "Publish with no handlers does not crash");
}

// ---- Publish pointer ----

static void test_publish_pointer() {
    SECTION("Publish Pointer");
    fm::EventDispatcher dispatcher;

    int received = 0;
    dispatcher.subscribe<MyEvent>([&](const MyEvent& e) { received = e.value; });

    MyEvent event;
    event.value = 555;
    dispatcher.publishPtr(&event);
    CHECK(received == 555, "Publish pointer delivers event");

    // Null pointer should be safe.
    dispatcher.publishPtr<MyEvent>(static_cast<MyEvent*>(nullptr));
    CHECK(received == 555, "Publish null pointer is safe");
}

// ---- Mouse events ----

static void test_mouse_events() {
    SECTION("Mouse Events");
    fm::EventDispatcher dispatcher;

    int clickX = 0, clickY = 0, moveX = 0, moveY = 0;
    dispatcher.subscribe<fm::MousePressedEvent>(
        [&](const fm::MousePressedEvent& e) { clickX = e.x; clickY = e.y; });
    dispatcher.subscribe<fm::MouseMovedEvent>(
        [&](const fm::MouseMovedEvent& e) { moveX = e.x; moveY = e.y; });

    fm::MousePressedEvent click;
    click.button = fm::MouseButton::Left;
    click.x = 300;
    click.y = 200;
    dispatcher.publish(click);

    fm::MouseMovedEvent move;
    move.x = 150;
    move.y = 75;
    dispatcher.publish(move);

    CHECK(clickX == 300 && clickY == 200, "MousePressedEvent delivered");
    CHECK(moveX == 150 && moveY == 75, "MouseMovedEvent delivered");
}

// ---- Scene events ----

static void test_scene_events() {
    SECTION("Scene Events");
    fm::EventDispatcher dispatcher;

    std::string from, to;
    dispatcher.subscribe<fm::SceneChangedEvent>(
        [&](const fm::SceneChangedEvent& e) { from = e.fromScene; to = e.toScene; });

    fm::SceneChangedEvent ev;
    ev.fromScene = "Menu";
    ev.toScene = "Level1";
    dispatcher.publish(ev);

    CHECK(from == "Menu", "fromScene delivered");
    CHECK(to == "Level1", "toScene delivered");
}

// ---- Multiple dispatchers ----

static void test_multiple_dispatchers() {
    SECTION("Multiple Dispatchers");
    fm::EventDispatcher dispatcher1;
    fm::EventDispatcher dispatcher2;

    int count1 = 0, count2 = 0;
    dispatcher1.subscribe<MyEvent>([&](const MyEvent&) { ++count1; });
    dispatcher2.subscribe<MyEvent>([&](const MyEvent&) { ++count2; });

    MyEvent event;
    dispatcher1.publish(event);

    CHECK(count1 == 1, "Dispatcher 1 received event");
    CHECK(count2 == 0, "Dispatcher 2 did not receive event");

    dispatcher2.publish(event);
    CHECK(count2 == 1, "Dispatcher 2 received event on its own publish");
}

int main() {
    std::printf("=== Event System Step 27f ===\n");

    test_subscribe_publish();
    test_multiple_handlers();
    test_multiple_event_types();
    test_unsubscribe();
    test_unsubscribe_nonexistent();
    test_unsubscribe_all();
    test_clear();
    test_member_function_subscription();
    test_handler_during_dispatch();
    test_counting();
    test_publish_no_handlers();
    test_publish_pointer();
    test_mouse_events();
    test_scene_events();
    test_multiple_dispatchers();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
