#include <unity.h>
#include "fng_event.h"

void setUp() {}
void tearDown() {}

class Payments {};
class EntityCommand {};

void test_wrong_event_preserves_registered_handler()
{
    int calls = 0;
    std::function<void(Payments &)> handler;
    fng_event::bind(FngEvent::Payments, handler, [&](Payments &) { ++calls; });
    fng_event::bind(FngEvent::Init, handler, [&](Payments &) { calls = -1; });
    TEST_ASSERT_TRUE(static_cast<bool>(handler));
    Payments payment;
    handler(payment);
    TEST_ASSERT_EQUAL_INT(1, calls);
}

void test_wrong_event_cannot_install_entity_fallback()
{
    std::vector<std::function<void(EntityCommand &)>> handlers;
    fng_event::bind(FngEvent::Payment, handlers, [](EntityCommand &) {});
    TEST_ASSERT_TRUE(handlers.empty());
    fng_event::bind(FngEvent::Entities, handlers, [](EntityCommand &) {});
    TEST_ASSERT_EQUAL_UINT(1, handlers.size());
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_wrong_event_preserves_registered_handler);
    RUN_TEST(test_wrong_event_cannot_install_entity_fallback);
    return UNITY_END();
}
