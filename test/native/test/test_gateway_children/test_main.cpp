#include <unity.h>
#include <string>
#include <thread>
#include <vector>
#include "gateway_children.h"

using namespace fng_gateway;

namespace {
// A gateway with a scripted link. Log entries: "+id" online, "-id" offline,
// "id=reading", "!cmd"/"?cmd" confirmed/failed, "unbound id".
struct Bench {
    Children children;
    ChildLink link;
    std::vector<std::string> log;
    uint32_t now;
    bool synced = false;
    bool linkFails = false;

    explicit Bench(uint32_t start = 1000) : now(start)
    {
        link.status = [this](const FngText &id, bool online) {
            log.push_back((online ? "+" : "-") + std::string(id.c_str()) + (linkFails ? " failed" : ""));
            return !linkFails;
        };
        link.reading = [this](const FngText &id, const FngText &reading) {
            log.push_back(std::string(id.c_str()) + "=" + reading.c_str());
            return true;
        };
        link.outcome = [this](const Outcome &o) { log.push_back((o.confirmed ? "!" : "?") + std::string(o.commandId.c_str())); };
        link.unbound = [this](const FngText &id, bool registered) {
            log.push_back(std::string(registered ? "unbound " : "stranger ") + id.c_str());
        };
    }
    void routes(std::vector<std::pair<const char *, int>> list, bool sameSession = true)
    {
        std::map<FngText, GatewayRoute> next;
        for (const auto &entry : list) {
            GatewayRoute route;
            route.localDeviceId = entry.first;
            route.deviceId = "device";
            route.routeVersion = entry.second;
            next[route.localDeviceId] = route;
        }
        children.setRoutes(std::move(next), sameSession);
        synced = true;
    }
    void reconnect()
    {
        children.reset();
        synced = false;
    }
    bool push(const char *id, const char *reading) { return children.push(id, reading, synced, now); }
    void loop(uint32_t elapsed = 0)
    {
        now += elapsed;
        children.drain(link);
        children.step(now, synced, link);
    }
    // Runs time forward in small steps, like a real loop().
    void run(uint32_t ms)
    {
        for (uint32_t t = 0; t < ms; t += 100) loop(100);
    }
    std::string take()
    {
        std::string all;
        for (const auto &entry : log) all += (all.empty() ? "" : ",") + entry;
        log.clear();
        return all;
    }
    size_t count(const std::string &entry) const
    {
        size_t n = 0;
        for (const auto &e : log) n += e == entry;
        return n;
    }
};

#define EXPECT(text, bench) TEST_ASSERT_EQUAL_STRING(text, (bench).take().c_str())
}

void setUp() {}
void tearDown() {}

void test_silent_child_is_never_reported()
{
    Bench b;
    b.children.add("a");
    b.routes({{"a", 1}});
    b.run(200000);
    EXPECT("", b);
    TEST_ASSERT_TRUE(b.children.isBound("a"));
    TEST_ASSERT_FALSE(b.children.isOnline("a"));
}

void test_first_reading_waits_for_the_online_report()
{
    Bench b;
    b.routes({{"a", 1}});
    TEST_ASSERT_TRUE(b.push("a", "1"));
    b.loop();
    EXPECT("+a", b);
    TEST_ASSERT_TRUE(b.children.isOnline("a"));
    b.loop(settleMs - 1);
    EXPECT("", b);
    b.loop(1);
    EXPECT("a=1", b);
    TEST_ASSERT_TRUE(b.push("a", "2"));
    b.loop();
    EXPECT("a=2", b);
}

void test_renewal_and_lapse()
{
    Bench b;
    b.routes({{"a", 1}});
    b.children.seen("a", b.now);
    b.run(offlineAfterDefaultMs - 1000);
    TEST_ASSERT_EQUAL(3, b.count("+a"));
    TEST_ASSERT_EQUAL(0, b.count("-a"));
    b.take();
    b.run(2000);
    EXPECT("-a", b);
    TEST_ASSERT_FALSE(b.children.isOnline("a"));
    b.run(120000);
    EXPECT("", b);
    b.children.seen("a", b.now);
    b.loop();
    EXPECT("+a", b);
}

void test_a_slow_child_keeps_its_platform_lease()
{
    Bench b;
    b.children.setOfflineAfter("a", 900000);
    b.routes({{"a", 1}});
    b.children.seen("a", b.now);
    b.run(890000);
    TEST_ASSERT_EQUAL(15, b.count("+a"));
    TEST_ASSERT_EQUAL(0, b.count("-a"));
}

void test_failed_report_is_retried_once_a_second_and_holds_readings()
{
    Bench b;
    b.routes({{"a", 1}});
    b.linkFails = true;
    b.push("a", "1");
    b.run(3000);
    TEST_ASSERT_EQUAL(3, b.log.size());
    b.linkFails = false;
    b.take();
    b.run(1000);
    EXPECT("+a", b);
    b.run(settleMs);
    EXPECT("a=1", b);
}

void test_probe()
{
    Bench b;
    int calls = 0;
    bool answers = true;
    b.children.setProbe("a", [&] { ++calls; return answers; });
    b.loop();
    TEST_ASSERT_EQUAL(0, calls); // not bound yet
    b.routes({{"a", 1}});
    b.loop();
    b.loop();
    TEST_ASSERT_EQUAL(1, calls);
    EXPECT("+a", b);
    answers = false;
    b.run(renewMs + 200);
    TEST_ASSERT_EQUAL(2, calls);
    TEST_ASSERT_EQUAL(1, b.count("-a"));
    TEST_ASSERT_FALSE(b.children.isOnline("a"));
}

void test_one_probe_per_pass_and_the_link_stays_unlocked()
{
    Bench b;
    int calls = 0;
    for (const char *id : {"a", "b", "c"})
        b.children.setProbe(id, [&b, &calls, id] {
            ++calls;
            b.children.isOnline(id); // would deadlock under a held lock
            b.push(id, "1");
            return true;
        });
    b.routes({{"a", 1}, {"b", 1}, {"c", 1}});
    b.loop();
    TEST_ASSERT_EQUAL(1, calls);
    b.loop();
    b.loop();
    b.loop();
    TEST_ASSERT_EQUAL(3, calls);
}

void test_nothing_is_replayed_after_a_reconnect()
{
    Bench b;
    b.routes({{"a", 1}});
    b.push("a", "held");
    b.loop();
    b.push("a", "queued");
    b.reconnect();
    TEST_ASSERT_FALSE(b.push("a", "offline"));
    b.loop();
    b.take();
    TEST_ASSERT_FALSE(b.children.isOnline("a"));
    b.routes({{"a", 1}}, false);
    b.loop();
    EXPECT("+a", b); // the contact counted
    b.run(5000);
    EXPECT("", b); // the readings did not
}

void test_changed_route_is_announced_again()
{
    Bench b;
    b.routes({{"a", 1}});
    b.push("a", "old");
    b.loop();
    b.routes({{"a", 1}});
    b.loop();
    EXPECT("+a", b); // an unchanged refresh keeps the state
    b.routes({{"a", 2}});
    b.run(3000);
    EXPECT("+a", b);
}

void test_unbound_children_are_named_once()
{
    Bench b;
    b.children.add("a");
    b.loop();
    EXPECT("", b); // unknown until the first snapshot
    b.routes({});
    TEST_ASSERT_TRUE(b.push("x", "1"));
    b.run(2000);
    b.push("x", "2");
    b.run(2000);
    EXPECT("unbound a,stranger x", b);
    b.routes({{"a", 1}, {"x", 1}});
    b.loop();
    EXPECT("+x", b); // recent contact is enough once it is bound
    b.routes({});
    b.loop();
    EXPECT("unbound a,stranger x", b);
}

void test_strangers_are_bounded_and_forgotten()
{
    Bench b;
    b.routes({{"known", 1}});
    for (int i = 0; i < 200; ++i) {
        b.children.seen(FngText(i), b.now);
        b.loop();
    }
    TEST_ASSERT_EQUAL(strangersMax, b.log.size());
    b.take();
    b.children.seen("known", b.now);
    b.loop();
    EXPECT("+known", b);
    b.run(offlineAfterDefaultMs + 1000);
    b.take();
    b.children.seen("fresh", b.now); // the old ones made room
    b.loop();
    EXPECT("stranger fresh", b);
}

void test_held_readings_drop_the_oldest()
{
    Bench b;
    b.routes({{"a", 1}});
    for (int i = 0; i < 20; ++i) {
        b.push("a", FngText(i).c_str());
        b.loop();
    }
    b.take();
    b.run(10000);
    TEST_ASSERT_EQUAL(heldMax, b.log.size());
    TEST_ASSERT_EQUAL_STRING("a=4", b.log.front().c_str());
    TEST_ASSERT_EQUAL_STRING("a=19", b.log.back().c_str());
}

void test_readings_stay_below_the_platform_limit_and_take_turns()
{
    Bench b;
    b.routes({{"a", 1}, {"b", 1}});
    b.children.seen("a", b.now);
    b.children.seen("b", b.now);
    b.loop();
    b.run(3000);
    b.take();
    for (int i = 0; i < 100; ++i) {
        b.push("a", "1");
        b.push("b", "1");
        b.loop(100);
    }
    TEST_ASSERT_LESS_OR_EQUAL(50, b.log.size());
    TEST_ASSERT_GREATER_THAN(40, b.log.size());
    TEST_ASSERT_INT_WITHIN(1, b.count("a=1"), b.count("b=1"));
}

void test_statuses_are_spread_over_passes()
{
    Bench b;
    std::map<FngText, GatewayRoute> next;
    for (int i = 0; i < 20; ++i) {
        GatewayRoute route;
        route.localDeviceId = FngText(i);
        route.routeVersion = 1;
        next[route.localDeviceId] = route;
        b.children.seen(route.localDeviceId, b.now);
    }
    b.children.setRoutes(std::move(next), true);
    b.synced = true;
    b.loop();
    TEST_ASSERT_EQUAL(statusesPerStep, b.log.size());
    b.loop();
    b.loop();
    b.loop();
    TEST_ASSERT_EQUAL(20, b.log.size());
}

void test_inbox_limit()
{
    Bench b;
    b.routes({{"a", 1}});
    for (int i = 0; i < FNG_GATEWAY_INBOX_MAX; ++i) TEST_ASSERT_TRUE(b.push("a", "1"));
    TEST_ASSERT_FALSE(b.push("a", "1"));
    TEST_ASSERT_TRUE(b.children.seen("a", b.now)); // merged into a waiting item
    TEST_ASSERT_FALSE(b.children.seen("b", b.now));
    TEST_ASSERT_FALSE(b.children.resolve("a", Outcome(), b.now));
    b.loop();
    TEST_ASSERT_TRUE(b.push("a", "1"));
}

void test_outcomes_keep_their_order_and_confirm_is_contact()
{
    Bench b;
    b.routes({{"a", 1}, {"b", 1}});
    Outcome ok, bad;
    ok.commandId = "1";
    ok.confirmed = true;
    bad.commandId = "2";
    b.children.resolve("a", ok, b.now);
    b.children.resolve("b", bad, b.now);
    b.loop();
    EXPECT("!1,?2,+a", b);
}

void test_clock_wrap()
{
    Bench b(UINT32_MAX - 5000);
    b.routes({{"a", 1}});
    b.push("a", "1");
    b.run(70000);
    EXPECT("+a,a=1,+a", b);
    TEST_ASSERT_TRUE(b.children.isOnline("a"));
    b.run(offlineAfterDefaultMs);
    TEST_ASSERT_FALSE(b.children.isOnline("a"));
    b.take();
    b.loop(0x90000000U); // weeks later: the old contact must not look recent
    b.loop(0x70000000U);
    EXPECT("", b);
    TEST_ASSERT_EQUAL_UINT32(0, age(100, 101)); // stamped after now was read
}

void test_push_from_other_tasks()
{
    Bench b;
    b.routes({{"a", 1}, {"b", 1}});
    std::atomic<int> accepted{0};
    std::atomic<int> running{2};
    auto radio = [&](const char *id) {
        for (int i = 0; i < 5000; ++i) {
            if (b.children.push(id, "1", true, 1000)) ++accepted;
            b.children.isOnline(id);
        }
        --running;
    };
    std::thread one(radio, "a"), two(radio, "b");
    while (running > 0) b.loop();
    one.join();
    two.join();
    b.loop();
    TEST_ASSERT_GREATER_THAN(0, accepted.load());
    TEST_ASSERT_TRUE(b.children.isOnline("a"));
    TEST_ASSERT_TRUE(b.children.isOnline("b"));
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_silent_child_is_never_reported);
    RUN_TEST(test_first_reading_waits_for_the_online_report);
    RUN_TEST(test_renewal_and_lapse);
    RUN_TEST(test_a_slow_child_keeps_its_platform_lease);
    RUN_TEST(test_failed_report_is_retried_once_a_second_and_holds_readings);
    RUN_TEST(test_probe);
    RUN_TEST(test_one_probe_per_pass_and_the_link_stays_unlocked);
    RUN_TEST(test_nothing_is_replayed_after_a_reconnect);
    RUN_TEST(test_changed_route_is_announced_again);
    RUN_TEST(test_unbound_children_are_named_once);
    RUN_TEST(test_strangers_are_bounded_and_forgotten);
    RUN_TEST(test_held_readings_drop_the_oldest);
    RUN_TEST(test_readings_stay_below_the_platform_limit_and_take_turns);
    RUN_TEST(test_statuses_are_spread_over_passes);
    RUN_TEST(test_inbox_limit);
    RUN_TEST(test_outcomes_keep_their_order_and_confirm_is_contact);
    RUN_TEST(test_clock_wrap);
    RUN_TEST(test_push_from_other_tasks);
    return UNITY_END();
}
