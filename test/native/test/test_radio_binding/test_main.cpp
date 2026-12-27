#include <unity.h>
#include "radio_binding.h"

void setUp() {}
void tearDown() {}

static const char *challenge = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
static const char *proof = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
static const char *hello = "123456789abcdef123456789";

void test_only_explicit_pairing_can_relay_a_challenge()
{
    fng_radio::GatewayBinding gateway;
    fng_radio::PairWindow child;
    TEST_ASSERT_FALSE(gateway.invite("child", hello, 10));
    gateway.open(20);
    TEST_ASSERT_TRUE(gateway.invite("child", hello, 30));
    TEST_ASSERT_FALSE(gateway.invite("other", hello, 35));
    TEST_ASSERT_FALSE(gateway.offer("other", challenge, 40));
    TEST_ASSERT_TRUE(gateway.offer("child", challenge, 50));
    FngText frame = gateway.question(60);
    TEST_ASSERT_FALSE(child.answer(frame, "child", hello, 60).length());
    child.open(65);
    TEST_ASSERT_FALSE(child.answer(frame, "other", hello, 70).length());
    TEST_ASSERT_FALSE(child.answer(frame, "child", "wrong", 70).length());
    TEST_ASSERT_EQUAL_STRING(challenge, child.answer(frame, "child", hello, 70).c_str());
    TEST_ASSERT_FALSE(gateway.confirm("child", proof, proof, 75));
    TEST_ASSERT_TRUE(gateway.confirm("child", challenge, proof, 80));
    TEST_ASSERT_FALSE(gateway.confirm("child", challenge, proof, 90));
    TEST_ASSERT_FALSE(gateway.pending(60020));
    TEST_ASSERT_FALSE(child.answer(frame, "child", hello, 60065).length());
}

void test_route_requests_are_session_scoped_and_retries_are_throttled()
{
    fng_radio::GatewayBinding gateway;
    gateway.open(UINT32_MAX - 20);
    TEST_ASSERT_FALSE(gateway.invite("bad\"id", hello, 5));
    TEST_ASSERT_TRUE(gateway.invite("child", hello, 10));
    FngText wire;
    gateway.append(wire, "", 15);
    TEST_ASSERT_EQUAL_UINT(0, wire.length());
    gateway.append(wire, "gw:1", 20);
    TEST_ASSERT_EQUAL_STRING(",\"gateway_session\":\"gw:1\",\"pair_id\":\"child\"", wire.c_str());
    TEST_ASSERT_FALSE(gateway.due(5019));
    TEST_ASSERT_TRUE(gateway.due(5020));
    TEST_ASSERT_TRUE(gateway.offer("child", challenge, 5021));
    TEST_ASSERT_FALSE(gateway.due(5022));
    TEST_ASSERT_TRUE(gateway.confirm("child", challenge, proof, 5023));
    wire = "";
    gateway.append(wire, "gw:1", 5024);
    TEST_ASSERT_TRUE(wire.indexOf("\"pair_challenge\":\"0123456789abcdef") > 0);
    TEST_ASSERT_TRUE(wire.indexOf("\"pair_proof\":\"aaaaaaaa") > 0);
    gateway.close();
    TEST_ASSERT_FALSE(gateway.due(30000));
}

void test_button_needs_a_new_press_after_startup()
{
    fng_radio::PairButton button;
    TEST_ASSERT_FALSE(button.pressed(true, 1));
    TEST_ASSERT_FALSE(button.pressed(true, 4000));
    TEST_ASSERT_FALSE(button.pressed(false, 4050));
    TEST_ASSERT_FALSE(button.pressed(true, 4100));
    TEST_ASSERT_TRUE(button.pressed(true, 5100));
    TEST_ASSERT_FALSE(button.pressed(true, 65100));
}

void test_retry_gets_a_fresh_challenge_for_the_same_child_only()
{
    fng_radio::GatewayBinding gateway;
    gateway.open(0);
    TEST_ASSERT_TRUE(gateway.invite("child", hello, 20));
    TEST_ASSERT_TRUE(gateway.offer("child", challenge, 30));
    TEST_ASSERT_TRUE(gateway.confirm("child", challenge, proof, 40));
    FngText wire;
    gateway.append(wire, "gw:1", 50);
    TEST_ASSERT_FALSE(gateway.invite("other", hello, 26000));
    wire = "";
    gateway.append(wire, "gw:1", 26001);
    TEST_ASSERT_EQUAL_STRING(",\"gateway_session\":\"gw:1\",\"pair_id\":\"child\"", wire.c_str());
    TEST_ASSERT_FALSE(gateway.confirm("child", challenge, proof, 26003));
    TEST_ASSERT_TRUE(gateway.offer("child", proof, 26004));
    TEST_ASSERT_TRUE(gateway.confirm("child", proof, challenge, 26005));
    TEST_ASSERT_FALSE(gateway.pending(60000));
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_only_explicit_pairing_can_relay_a_challenge);
    RUN_TEST(test_route_requests_are_session_scoped_and_retries_are_throttled);
    RUN_TEST(test_button_needs_a_new_press_after_startup);
    RUN_TEST(test_retry_gets_a_fresh_challenge_for_the_same_child_only);
    return UNITY_END();
}
