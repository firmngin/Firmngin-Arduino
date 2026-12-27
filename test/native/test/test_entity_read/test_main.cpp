#include <unity.h>
#include "entity_read.h"

void setUp() {}
void tearDown() {}

struct Relay {
    FngText key() const { return "4"; }
};
static Relay relay;
static bool active;
ON_ENTITY_READ(relay, []() { return active; });

void test_macro_and_instance_use_the_same_key()
{
    FngEntityReaders device;
    device.loadDefaults();
    FngText value;
    active = false;
    TEST_ASSERT_TRUE(device.read("4", value));
    TEST_ASSERT_EQUAL_STRING("0", value.c_str());
    active = true;
    TEST_ASSERT_TRUE(device.read("4", value));
    TEST_ASSERT_EQUAL_STRING("1", value.c_str());

    FngEntityReaders other;
    other.onEntityRead("4", []() { return 73; });
    other.loadDefaults();
    TEST_ASSERT_TRUE(other.read("4", value));
    TEST_ASSERT_EQUAL_STRING("73", value.c_str());
    TEST_ASSERT_TRUE(device.read("4", value));
    TEST_ASSERT_EQUAL_STRING("1", value.c_str());
}

void test_command_uses_readback_even_when_it_disagrees()
{
    FngEntityReaders readers;
    readers.onEntityRead("4", []() { return false; });
    readers.onEntityRead("temp", []() { return NAN; });
    FngText value;
    TEST_ASSERT_TRUE(readers.afterCommand("4", "1", value));
    TEST_ASSERT_EQUAL_STRING("0", value.c_str());
    TEST_ASSERT_FALSE(readers.afterCommand("temp", "1", value));
    TEST_ASSERT_TRUE(readers.afterCommand("legacy", "1", value));
    TEST_ASSERT_EQUAL_STRING("1", value.c_str());
}

void test_reconnect_samples_again_and_rejects_previous_session()
{
    FngEntityReaders readers;
    bool level = true;
    readers.onEntityRead("4", [&]() { return level; });
    readers.onEntityRead("5", []() { return "auto"; });
    FngText key, value;
    readers.connected(7, 10);
    TEST_ASSERT_FALSE(readers.next(7, 20, key, value));
    readers.initialized(7);
    TEST_ASSERT_TRUE(readers.next(7, 21, key, value));
    TEST_ASSERT_EQUAL_STRING("4", key.c_str());
    TEST_ASSERT_EQUAL_STRING("1", value.c_str());
    TEST_ASSERT_FALSE(readers.next(7, 22, key, value));
    TEST_ASSERT_FALSE(readers.next(8, 2000, key, value));
    readers.connected(8, 2000);
    level = false;
    readers.initialized(7);
    TEST_ASSERT_FALSE(readers.next(8, 2010, key, value));
    TEST_ASSERT_TRUE(readers.next(8, 7000, key, value));
    TEST_ASSERT_EQUAL_STRING("0", value.c_str());
    TEST_ASSERT_TRUE(readers.next(8, 8100, key, value));
    TEST_ASSERT_EQUAL_STRING("auto", value.c_str());
    TEST_ASSERT_FALSE(readers.next(8, 9300, key, value));
}

void test_late_init_resamples_after_fallback_only_once()
{
    FngEntityReaders readers;
    bool level = false;
    readers.onEntityRead("4", [&]() { return level; });
    FngText key, value;
    readers.connected(1, 0);
    TEST_ASSERT_TRUE(readers.next(1, 5000, key, value));
    level = true;
    readers.initialized(1);
    TEST_ASSERT_FALSE(readers.next(1, 5001, key, value));
    TEST_ASSERT_TRUE(readers.next(1, 6100, key, value));
    TEST_ASSERT_EQUAL_STRING("1", value.c_str());
    readers.initialized(1);
    TEST_ASSERT_FALSE(readers.next(1, 7500, key, value));
}

void test_device_snapshot_is_one_batch_and_retries_with_fresh_values()
{
    FngEntityReaders readers;
    bool level = true;
    readers.onEntityRead("4", [&]() { return level; });
    readers.onEntityRead("5", []() { return false; });
    readers.onEntityRead("invalid", []() { return NAN; });
    readers.connected(1, 0);
    int calls = 0;
    FngText sent;
    auto publish = [&](const char *payload) {
        sent = payload;
        return ++calls > 1;
    };
    auto remember = [](const FngText &, const FngText &) {};
    readers.batch<256>(1, 10, 10, remember, publish);
    TEST_ASSERT_EQUAL_INT(0, calls);
    readers.initialized(1);
    readers.batch<256>(1, 20, 20, remember, publish);
    TEST_ASSERT_EQUAL_INT(0, calls); // Leave the first window for firmware info.
    readers.batch<256>(1, 1100, 20, remember, publish);
    TEST_ASSERT_EQUAL_INT(1, calls);
    TEST_ASSERT_EQUAL_STRING(R"({"t":20,"readback":true,"items":[{"k":"4","v":"1"},{"k":"5","v":"0"}]})", sent.c_str());
    level = false;
    readers.batch<256>(1, 2200, 1120, remember, publish);
    TEST_ASSERT_EQUAL_STRING(R"({"t":1120,"readback":true,"items":[{"k":"4","v":"0"},{"k":"5","v":"0"}]})", sent.c_str());
    readers.batch<256>(1, 3300, 2220, remember, publish);
    TEST_ASSERT_EQUAL_INT(2, calls);
}

void test_batch_split_waits_for_next_window_and_stays_in_session()
{
    FngEntityReaders readers;
    readers.onEntityRead("1", []() { return "oversized-value-that-cannot-fit-in-the-test-packet"; });
    readers.onEntityRead("4", []() { return true; });
    readers.onEntityRead("5", []() { return false; });
    readers.connected(9, 0);
    int calls = 0;
    FngText sent;
    auto publish = [&](const char *payload) { ++calls; sent = payload; return true; };
    auto remember = [](const FngText &, const FngText &) {};
    readers.batch<66>(9, 5000, 1, remember, publish);
    TEST_ASSERT_EQUAL_STRING(R"({"t":1,"readback":true,"items":[{"k":"4","v":"1"}]})", sent.c_str());
    readers.batch<66>(9, 5001, 2, remember, publish);
    readers.batch<66>(10, 6100, 3, remember, publish);
    TEST_ASSERT_EQUAL_INT(1, calls);
    readers.batch<66>(9, 6100, 4, remember, publish);
    TEST_ASSERT_EQUAL_STRING(R"({"t":4,"readback":true,"items":[{"k":"5","v":"0"}]})", sent.c_str());
    TEST_ASSERT_EQUAL_INT(2, calls);
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_batch_split_waits_for_next_window_and_stays_in_session);
    RUN_TEST(test_device_snapshot_is_one_batch_and_retries_with_fresh_values);
    RUN_TEST(test_late_init_resamples_after_fallback_only_once);
    RUN_TEST(test_reconnect_samples_again_and_rejects_previous_session);
    RUN_TEST(test_command_uses_readback_even_when_it_disagrees);
    RUN_TEST(test_macro_and_instance_use_the_same_key);
    return UNITY_END();
}
