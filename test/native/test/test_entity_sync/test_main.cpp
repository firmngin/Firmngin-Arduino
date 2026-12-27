#include <unity.h>
#include "entity_sync.h"

void setUp() {}
void tearDown() {}

void test_restore_is_opt_in_and_only_accepts_outputs()
{
    FngConnectSync sync;
    sync.connected(1, 0);
    TEST_ASSERT_FALSE(sync.takeInit(1, 10));
    sync.setSyncOnConnect(true);
    sync.connected(2, 100);
    TEST_ASSERT_TRUE(sync.takeInit(2, 110));
    FngText value;
    TEST_ASSERT_FALSE(sync.output("4", 31, "1", value));
    TEST_ASSERT_FALSE(sync.output("4", 41, "invalid", value));
    TEST_ASSERT_TRUE(sync.output("4", 41, "true", value));
    TEST_ASSERT_EQUAL_STRING("1", value.c_str());
    TEST_ASSERT_TRUE(sync.output("5", 22, "73", value));
    TEST_ASSERT_EQUAL_STRING("73", value.c_str());
    sync.setSyncOnConnect(false);
    sync.connected(3, 200);
    TEST_ASSERT_FALSE(sync.takeInit(3, 210));
}

void test_fresh_commands_win_over_duplicate_and_late_init()
{
    FngConnectSync sync;
    sync.setSyncOnConnect(true);
    sync.command(1, "6"); // Arrived before requestInit().
    sync.connected(1, 100);
    sync.command(1, "4");
    TEST_ASSERT_FALSE(sync.takeInit(0, 110));
    TEST_ASSERT_TRUE(sync.takeInit(1, 120));
    FngText value;
    TEST_ASSERT_FALSE(sync.output("6", 41, "1", value));
    TEST_ASSERT_FALSE(sync.output("4", 41, "1", value));
    TEST_ASSERT_TRUE(sync.output("5", 41, "0", value));
    TEST_ASSERT_FALSE(sync.output("5", 41, "1", value));
    TEST_ASSERT_FALSE(sync.takeInit(1, 130));
    sync.connected(2, 200);
    TEST_ASSERT_FALSE(sync.takeInit(2, 5200));
    sync.connected(3, 6000);
    TEST_ASSERT_TRUE(sync.takeInit(3, 6001));
    TEST_ASSERT_TRUE(sync.output("4", 41, "1", value));
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_fresh_commands_win_over_duplicate_and_late_init);
    RUN_TEST(test_restore_is_opt_in_and_only_accepts_outputs);
    return UNITY_END();
}
