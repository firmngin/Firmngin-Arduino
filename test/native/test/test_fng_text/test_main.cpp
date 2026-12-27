#include <unity.h>

#include <limits.h>
#include <map>
#include <string>
#include <vector>

#include "fng_text.h"
#include "fng_value.h"
#include "json.h"

void setUp() { fng_text_fail_alloc() = false; }
void tearDown() { fng_text_fail_alloc() = false; }

static const char *const kText23 = "12345678901234567890123";
static const char *const kText24 = "123456789012345678901234";

void test_inline_boundary_needs_no_heap()
{
    fng_text_fail_alloc() = true;
    FngText fits(kText23);
    TEST_ASSERT_EQUAL_STRING(kText23, fits.c_str());
    FngText tooLong(kText24);
    TEST_ASSERT_TRUE(tooLong.isEmpty());
    TEST_ASSERT_EQUAL_STRING("", tooLong.c_str());
    fng_text_fail_alloc() = false;
    fits += '4';
    TEST_ASSERT_EQUAL_STRING(kText24, fits.c_str());
    TEST_ASSERT_EQUAL_UINT(24, fits.length());
}

void test_failed_append_keeps_the_text()
{
    FngText text(kText23);
    fng_text_fail_alloc() = true;
    TEST_ASSERT_FALSE(text.concat("x"));
    TEST_ASSERT_FALSE(text.reserve(100));
    TEST_ASSERT_EQUAL_STRING(kText23, text.c_str());
    fng_text_fail_alloc() = false;
    text += "4";
    fng_text_fail_alloc() = true;
    const std::string big(500, 'x');
    TEST_ASSERT_FALSE(text.concat(big));
    TEST_ASSERT_EQUAL_STRING(kText24, text.c_str());
}

void test_failed_assignment_never_keeps_the_old_value()
{
    FngText secret("old");
    fng_text_fail_alloc() = true;
    secret = kText24;
    TEST_ASSERT_EQUAL_STRING("", secret.c_str());
}

void test_reserve_rejects_capacity_without_room_for_terminator()
{
    FngText text(kText24);
    TEST_ASSERT_FALSE(text.reserve(SIZE_MAX));
    TEST_ASSERT_EQUAL_STRING(kText24, text.c_str());
}

void test_own_content_can_be_the_source()
{
    FngText text("abcdefghijkl");
    text += text; // crosses from inline to heap
    TEST_ASSERT_EQUAL_STRING("abcdefghijklabcdefghijkl", text.c_str());
    for (int i = 0; i < 4; ++i)
        text.concat(text.c_str() + 1, text.length() - 1);
    TEST_ASSERT_EQUAL_UINT(369, text.length());
    FngText tail("0123456789");
    tail = tail.c_str() + 4;
    TEST_ASSERT_EQUAL_STRING("456789", tail.c_str());
    FngText &self = tail;
    tail = self;
    tail = std::move(self);
    TEST_ASSERT_EQUAL_STRING("456789", tail.c_str());
}

void test_copy_and_move()
{
    FngText heap(kText24);
    const char *memory = heap.c_str();
    FngText moved(std::move(heap));
    TEST_ASSERT_EQUAL_PTR(memory, moved.c_str());
    TEST_ASSERT_TRUE(heap.isEmpty());
    heap = "reused";
    TEST_ASSERT_EQUAL_STRING("reused", heap.c_str());
    FngText copy(moved);
    TEST_ASSERT_TRUE(copy.c_str() != moved.c_str());
    TEST_ASSERT_TRUE(copy == moved);
    copy = std::move(heap);
    TEST_ASSERT_EQUAL_STRING("reused", copy.c_str());
    std::vector<FngText> many;
    for (int i = 0; i < 50; ++i)
        many.push_back(FngText("a rather long value number ") + i);
    TEST_ASSERT_EQUAL_STRING("a rather long value number 0", many[0].c_str());
    TEST_ASSERT_EQUAL_STRING("a rather long value number 49", many[49].c_str());
}

void test_numbers()
{
    TEST_ASSERT_EQUAL_STRING("0", FngText(0).c_str());
    TEST_ASSERT_EQUAL_STRING("-2147483648", FngText(INT_MIN).c_str());
    TEST_ASSERT_EQUAL_STRING("-9223372036854775808", FngText(LLONG_MIN).c_str());
    TEST_ASSERT_EQUAL_STRING("18446744073709551615", FngText(ULLONG_MAX).c_str());
    TEST_ASSERT_EQUAL_STRING("200", FngText(static_cast<uint8_t>(200)).c_str());
    TEST_ASSERT_EQUAL_STRING("A", FngText('A').c_str());
    TEST_ASSERT_EQUAL_STRING("25.5000", FngText(25.5).c_str());
    TEST_ASSERT_EQUAL_STRING("25.5000", FngText(25.5f).c_str());
    TEST_ASSERT_EQUAL_STRING("-1.50", FngText(-1.5, 2).c_str());
    TEST_ASSERT_EQUAL_UINT(309 + 5, FngText(1.7e308).length());
    TEST_ASSERT_EQUAL_INT(-42, FngText(" -42 V").toInt());
    TEST_ASSERT_EQUAL_FLOAT(10.25f, FngText("10.25").toFloat());
    char small[4];
    TEST_ASSERT_EQUAL_UINT(3, fng_format_signed(small, sizeof(small), -12));
    TEST_ASSERT_EQUAL_UINT(0, fng_format_signed(small, sizeof(small), -123));
}

void test_compare_and_concatenate()
{
    const FngText on("on");
    TEST_ASSERT_TRUE(on == "on");
    TEST_ASSERT_TRUE("on" == on);
    TEST_ASSERT_TRUE(on == std::string("on"));
    TEST_ASSERT_TRUE(std::string("off") != on);
    TEST_ASSERT_FALSE(on == "on ");
    TEST_ASSERT_TRUE(FngText() == static_cast<const char *>(nullptr));
    TEST_ASSERT_TRUE(FngText("10") < FngText("9"));
    TEST_ASSERT_TRUE(FngText("1") < FngText("10"));
    TEST_ASSERT_EQUAL_STRING("a=1,b=c", ("a=" + FngText(1) + "," + std::string("b=") + 'c').c_str());
    std::map<FngText, int> keyed;
    keyed["2"] = 5;
    TEST_ASSERT_EQUAL_INT(1, static_cast<int>(keyed.count(FngText(2))));
    std::string plain = on;
    TEST_ASSERT_EQUAL_STRING("on", plain.c_str());
}

void test_search_and_slice()
{
    const FngText path("/d/abc/rs/7");
    TEST_ASSERT_EQUAL_INT(6, path.indexOf("/rs/"));
    TEST_ASSERT_EQUAL_INT(-1, path.indexOf("/rs/", 7));
    TEST_ASSERT_EQUAL_INT(9, path.lastIndexOf('/'));
    TEST_ASSERT_EQUAL_INT(6, path.lastIndexOf("/r"));
    TEST_ASSERT_EQUAL_STRING("7", path.substring(10).c_str());
    TEST_ASSERT_EQUAL_STRING("", path.substring(99).c_str());
    TEST_ASSERT_EQUAL_STRING("abc", path.substring(3, 6).c_str());
    TEST_ASSERT_TRUE(path.startsWith("/d/"));
    TEST_ASSERT_TRUE(path.endsWith("/7"));
    TEST_ASSERT_EQUAL_INT('\0', path[99]);
    FngText padded("  x y \n");
    padded.trim();
    TEST_ASSERT_EQUAL_STRING("x y", padded.c_str());
}

void test_topic_is_whole_or_absent()
{
    char topic[16];
    TEST_ASSERT_TRUE(fng_topic(topic, sizeof(topic), "d", "device7", "psb"));
    TEST_ASSERT_EQUAL_STRING("/d/device7/psb", topic);
    TEST_ASSERT_FALSE(fng_topic(topic, sizeof(topic), "d", "device789", "psb"));
    TEST_ASSERT_EQUAL_STRING("", topic);
    TEST_ASSERT_FALSE(fng_topic(topic, sizeof(topic), nullptr, "device7", "psb"));
    TEST_ASSERT_FALSE(fng_topic(topic, sizeof(topic), "d", "device7", nullptr));
    TEST_ASSERT_EQUAL_STRING("", topic);
}

struct Relay
{
    FngText name;
    const FngText &key() const { return name; }
};
enum Mode
{
    Off,
    Heat = 7
};
static const char *shown(const FngValue &value) { return value.c_str(); }
static const char *named(const FngKey &key) { return key.c_str(); }

void test_value_conversions_keep_their_output()
{
    volatile int counter = 12;
    char buffer[] = "raw";
    TEST_ASSERT_EQUAL_STRING("1", shown(true));
    TEST_ASSERT_EQUAL_STRING("0", shown(false));
    TEST_ASSERT_EQUAL_STRING("12", shown(counter));
    TEST_ASSERT_EQUAL_STRING("-3", shown(-3));
    TEST_ASSERT_EQUAL_STRING("65", shown('A'));
    TEST_ASSERT_EQUAL_STRING("7", shown(Heat));
    TEST_ASSERT_EQUAL_STRING("4294967295", shown(4294967295UL));
    TEST_ASSERT_EQUAL_STRING("25.5000", shown(25.5f));
    TEST_ASSERT_EQUAL_STRING("raw", shown(buffer));
    TEST_ASSERT_EQUAL_STRING("text", shown(FngText("text")));
    TEST_ASSERT_EQUAL_STRING("std", shown(std::string("std")));
    TEST_ASSERT_EQUAL_STRING("", shown(static_cast<const char *>(nullptr)));
    TEST_ASSERT_TRUE(FngValue(nullptr).isNull());
    TEST_ASSERT_EQUAL_STRING("4", named(4));
    TEST_ASSERT_EQUAL_STRING("0", named(0));
    TEST_ASSERT_EQUAL_STRING("temp", named("temp"));
    const Relay relay = {"relay_1"};
    TEST_ASSERT_EQUAL_STRING("relay_1", named(relay));
}

void test_value_decimals_are_clamped_and_never_truncated()
{
    TEST_ASSERT_EQUAL_STRING("3", FngValue(3.14159, -1).c_str());
    TEST_ASSERT_EQUAL_STRING("3.14", FngValue(3.14159, 2).c_str());
    TEST_ASSERT_EQUAL_STRING("3.141590", FngValue(3.14159, 9).c_str());
    TEST_ASSERT_FALSE(FngValue(-3.4e38, 6).overflowed());
    TEST_ASSERT_TRUE(FngValue(1e200, 2).overflowed());
    TEST_ASSERT_TRUE(FngValue(1e200).isNull());
}

void test_value_copy_owns_its_digits()
{
    FngValue *original = new FngValue(1234);
    FngValue copy(*original);
    delete original;
    TEST_ASSERT_EQUAL_STRING("1234", copy.c_str());
}

void test_array_builder_continues_in_a_copied_buffer()
{
    char first[64], second[64];
    fng_json::ArrayBuilder source(first, sizeof(first));
    source.reset();
    source.add("a", "1");
    fng_json::ArrayBuilder moved(source, second);
    memcpy(second, first, sizeof(second));
    memset(first, 'x', sizeof(first));
    moved.add("b", "2");
    TEST_ASSERT_EQUAL_STRING(R"([{"k":"a","v":"1"},{"k":"b","v":"2"}])", moved.build());
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_inline_boundary_needs_no_heap);
    RUN_TEST(test_failed_append_keeps_the_text);
    RUN_TEST(test_reserve_rejects_capacity_without_room_for_terminator);
    RUN_TEST(test_failed_assignment_never_keeps_the_old_value);
    RUN_TEST(test_own_content_can_be_the_source);
    RUN_TEST(test_copy_and_move);
    RUN_TEST(test_numbers);
    RUN_TEST(test_compare_and_concatenate);
    RUN_TEST(test_search_and_slice);
    RUN_TEST(test_topic_is_whole_or_absent);
    RUN_TEST(test_value_conversions_keep_their_output);
    RUN_TEST(test_value_decimals_are_clamped_and_never_truncated);
    RUN_TEST(test_value_copy_owns_its_digits);
    RUN_TEST(test_array_builder_continues_in_a_copied_buffer);
    return UNITY_END();
}
