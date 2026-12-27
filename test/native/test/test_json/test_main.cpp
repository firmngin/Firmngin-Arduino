#include <unity.h>

#include "json.h"

void test_json_parser_string_and_int()
{
    const char *json = "{\"pin\":\"123456\",\"ttl\":60,\"pin_met\":true}";
    fng_json::Parser p(json, strlen(json));

    char pin[16];
    TEST_ASSERT_EQUAL_UINT32(6, p.getString("pin", pin, sizeof(pin)));
    TEST_ASSERT_EQUAL_STRING("123456", pin);
    TEST_ASSERT_EQUAL_INT(60, p.getInt("ttl", 0));
    TEST_ASSERT_TRUE(p.getBool("pin_met", false));
}

void test_json_builder_escape()
{
    char buf[128];
    fng_json::Builder b(buf, sizeof(buf));
    b.reset();
    TEST_ASSERT_TRUE(b.add("k", "a\"b"));
    const char *out = b.build();
    TEST_ASSERT_NOT_NULL(strstr(out, "\\\""));
}

void test_json_builder_uint64_is_unquoted()
{
    char buf[64];
    fng_json::Builder b(buf, sizeof(buf));
    b.reset();
    TEST_ASSERT_TRUE(b.add("t", UINT64_C(1783652400123)));
    TEST_ASSERT_EQUAL_STRING("{\"t\":1783652400123}", b.build());
}

void test_json_array_builder()
{
    char buf[256];
    fng_json::ArrayBuilder a(buf, sizeof(buf));
    a.reset();
    TEST_ASSERT_TRUE(a.add("gpio_1", "1"));
    TEST_ASSERT_TRUE(a.add("temp", "25.5"));
    TEST_ASSERT_EQUAL_INT(2, a.count());
    const char *out = a.build();
    TEST_ASSERT_NOT_NULL(strstr(out, "\"k\":\"gpio_1\""));
}

void test_json_builder_escapes_control_characters()
{
    char buf[64];
    fng_json::Builder b(buf, sizeof(buf));
    b.reset();
    TEST_ASSERT_TRUE(b.add("l", "\x1b[31mred\x08\x0c"));
    TEST_ASSERT_EQUAL_STRING("{\"l\":\"\\u001b[31mred\\b\\f\"}", b.build());
}

void test_json_escape_never_splits_an_escape()
{
    char out[8];
    // \x01 needs six output bytes; with room for five plus NUL it is dropped whole.
    const size_t written = fng_json::_jsonEscape("ab\x01", out, 6);
    TEST_ASSERT_EQUAL_UINT32(2, written);
    TEST_ASSERT_EQUAL_STRING("ab", out);
}

void test_json_parser_decodes_unicode_escapes()
{
    const char *json = "{\"a\":\"caf\\u00e9\",\"b\":\"\\ud83d\\ude00\",\"c\":\"x\\/y\\b\"}";
    fng_json::Parser p(json, strlen(json));
    char buf[32];
    p.getString("a", buf, sizeof(buf));
    TEST_ASSERT_EQUAL_STRING("caf\xc3\xa9", buf);
    p.getString("b", buf, sizeof(buf));
    TEST_ASSERT_EQUAL_STRING("\xf0\x9f\x98\x80", buf);
    p.getString("c", buf, sizeof(buf));
    TEST_ASSERT_EQUAL_STRING("x/y\b", buf);
}

void test_json_parser_replaces_unpaired_surrogates()
{
    const char *json = "{\"high\":\"\\ud83d\",\"low\":\"\\ude00\",\"next\":\"\\ud83d\\u0041\"}";
    fng_json::Parser parser(json, strlen(json));
    char value[16];
    TEST_ASSERT_EQUAL_UINT32(3, parser.getString("high", value, sizeof(value)));
    TEST_ASSERT_EQUAL_STRING("\xef\xbf\xbd", value);
    TEST_ASSERT_EQUAL_UINT32(3, parser.getString("low", value, sizeof(value)));
    TEST_ASSERT_EQUAL_STRING("\xef\xbf\xbd", value);
    TEST_ASSERT_EQUAL_UINT32(4, parser.getString("next", value, sizeof(value)));
    TEST_ASSERT_EQUAL_STRING("\xef\xbf\xbd" "A", value);
}

void setUp(void) {}
void tearDown(void) {}

// Control characters take six bytes. Counted as two they ran past the buffer end.
void test_json_builders_reserve_room_for_control_characters()
{
    char memory[64];
    for (size_t capacity = 8; capacity <= 48; ++capacity) {
        memset(memory, '#', sizeof(memory));
        fng_json::ArrayBuilder list(memory, capacity);
        list.reset();
        list.add("\x01\x02", "\x03\x04");
        list.build();
        TEST_ASSERT_EQUAL_CHAR('#', memory[capacity]);
        fng_json::Builder object(memory, capacity);
        object.reset();
        object.add("\x01\x02", "\x03\x04");
        object.build();
        TEST_ASSERT_EQUAL_CHAR('#', memory[capacity]);
    }
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_json_parser_string_and_int);
    RUN_TEST(test_json_builder_escape);
    RUN_TEST(test_json_builder_uint64_is_unquoted);
    RUN_TEST(test_json_array_builder);
    RUN_TEST(test_json_builder_escapes_control_characters);
    RUN_TEST(test_json_escape_never_splits_an_escape);
    RUN_TEST(test_json_parser_decodes_unicode_escapes);
    RUN_TEST(test_json_parser_replaces_unpaired_surrogates);
    RUN_TEST(test_json_builders_reserve_room_for_control_characters);
    return UNITY_END();
}
