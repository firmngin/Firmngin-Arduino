#include <unity.h>

#include "fng_compat.h"

void test_fng_append_returns_true_and_keeps_embedded_nul()
{
    FString s = "ab";
    const char data[] = {'c', '\0', 'd'};
    TEST_ASSERT_TRUE(fng_append(s, data, sizeof(data)));
    const char expected[] = {'a', 'b', 'c', '\0', 'd'};
    TEST_ASSERT_EQUAL_UINT(5, s.size());
    TEST_ASSERT_EQUAL_MEMORY(expected, s.data(), sizeof(expected));
}

void test_fng_append_zero_length_is_noop()
{
    FString s = "ab";
    TEST_ASSERT_TRUE(fng_append(s, "xyz", 0));
    TEST_ASSERT_EQUAL_UINT(2, s.size());
    TEST_ASSERT_EQUAL_MEMORY("ab", s.data(), 2);
}

void setUp(void) {}
void tearDown(void) {}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_fng_append_returns_true_and_keeps_embedded_nul);
    RUN_TEST(test_fng_append_zero_length_is_noop);
    return UNITY_END();
}
