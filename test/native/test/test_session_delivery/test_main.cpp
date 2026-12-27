#include <unity.h>
#include "session_delivery.h"

void setUp() {}
void tearDown() {}

void test_reject_old_inbox_and_retained_commands()
{
    using fng_session::deliver;
    TEST_ASSERT_FALSE(deliver("/d/dev/rs/1", false, 3, 4, true, 10));
    TEST_ASSERT_FALSE(deliver("/c/dev/init", false, 4, 4, false, 10));
    TEST_ASSERT_FALSE(deliver("/d/dev/rs/1", true, 4, 4, true, 10));
    TEST_ASSERT_FALSE(deliver("/d/dev/gw/routes", true, 4, 4, true, 10));
    TEST_ASSERT_FALSE(deliver("/c/dev/init", true, 4, 4, true, 10));
    TEST_ASSERT_FALSE(deliver("/d/dev/rs/1", false, 4, 4, true, 15000));
    TEST_ASSERT_TRUE(deliver("/d/dev/rs/1", false, 4, 4, true, 100));
    TEST_ASSERT_TRUE(deliver("/c/dev/pm", false, 4, 4, true, 20000));
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_reject_old_inbox_and_retained_commands);
    return UNITY_END();
}
