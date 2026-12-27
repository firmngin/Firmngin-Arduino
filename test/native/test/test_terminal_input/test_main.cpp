#include <unity.h>
#include <initializer_list>
#include "../../../../examples/DeviceBilling/TerminalQR/TerminalInput.h"

void setUp() {}
void tearDown() {}

void test_partial_amount_waits_for_newline()
{
    TerminalInput input;
    for (char c : {'2', '0', '0', '0', '\r'})
        TEST_ASSERT_EQUAL(TerminalInput::Pending, input.push(c));
    TEST_ASSERT_EQUAL(TerminalInput::Ready, input.push('\n'));
    TEST_ASSERT_EQUAL_STRING("2000", input.text());
}

void test_overflow_discards_cancel_suffix_and_recovers()
{
    TerminalInput input;
    for (int i = 0; i < 33; ++i)
        TEST_ASSERT_EQUAL(TerminalInput::Pending, input.push('1'));
    TEST_ASSERT_EQUAL(TerminalInput::Pending, input.push('c'));
    TEST_ASSERT_EQUAL(TerminalInput::Rejected, input.push('\n'));
    TEST_ASSERT_EQUAL(TerminalInput::Pending, input.push('c'));
    TEST_ASSERT_EQUAL(TerminalInput::Ready, input.push('\n'));
    TEST_ASSERT_EQUAL_STRING("c", input.text());
}

void test_embedded_nul_cannot_submit_a_prefix()
{
    TerminalInput input;
    for (char c : {'2', '0', '0', '0', '\0', '1'})
        TEST_ASSERT_EQUAL(TerminalInput::Pending, input.push(c));
    TEST_ASSERT_EQUAL(TerminalInput::Rejected, input.push('\n'));
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_partial_amount_waits_for_newline);
    RUN_TEST(test_overflow_discards_cancel_suffix_and_recovers);
    RUN_TEST(test_embedded_nul_cannot_submit_a_prefix);
    return UNITY_END();
}
