#include <unity.h>
#include "gateway_delivery.h"

void setUp() {}
void tearDown() {}

void test_relay_delivery()
{
    TEST_ASSERT_EQUAL_INT(1, fng_gateway::qos);
    TEST_ASSERT_FALSE(fng_gateway::retain);
    TEST_ASSERT_TRUE(fng_gateway::fresh(100, 180099));
    TEST_ASSERT_FALSE(fng_gateway::fresh(100, 180100));
    TEST_ASSERT_TRUE(fng_gateway::fresh(UINT32_MAX - 2, 3));
}

void test_reconnect_requires_a_fresh_snapshot()
{
    using fng_gateway::acceptRoutes;
    TEST_ASSERT_FALSE(acceptRoutes("", "", "old", ""));
    TEST_ASSERT_FALSE(acceptRoutes("", "new-request", "old", "old-request"));
    TEST_ASSERT_FALSE(acceptRoutes("", "new-request", "old", ""));
    TEST_ASSERT_TRUE(acceptRoutes("", "new-request", "new", "new-request"));
    TEST_ASSERT_FALSE(acceptRoutes("new", "", "new", "new-request"));
    TEST_ASSERT_FALSE(acceptRoutes("new", "", "old", ""));
    TEST_ASSERT_TRUE(acceptRoutes("new", "", "new", ""));
    TEST_ASSERT_TRUE(acceptRoutes("new", "refresh", "new", "refresh"));
}

void test_duplicate_and_previous_session_commands_are_rejected()
{
    using fng_gateway::acceptCommand;
    TEST_ASSERT_FALSE(acceptCommand("", "", false));
    TEST_ASSERT_FALSE(acceptCommand("new", "old", false));
    TEST_ASSERT_FALSE(acceptCommand("new", "new", true));
    TEST_ASSERT_TRUE(acceptCommand("new", "new", false));
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_relay_delivery);
    RUN_TEST(test_reconnect_requires_a_fresh_snapshot);
    RUN_TEST(test_duplicate_and_previous_session_commands_are_rejected);
    return UNITY_END();
}
