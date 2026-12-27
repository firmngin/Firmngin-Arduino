#ifndef FNG_VALUE_H
#define FNG_VALUE_H

#include "fng_text.h"

// Argument types for pushEntity() and BatchState::add(): one conversion each
// instead of one overload per key/value combination. Numbers are formatted into the
// object itself, text is borrowed, so building one never allocates. Meant to live
// only for the call it is an argument of.
class FngValue
{
public:
    FngValue(const FngValue &other) { _copy(other); }
    FngValue &operator=(const FngValue &) = delete;

    // Scalars and pointers. A pointer that is not text does not compile, instead of
    // quietly converting to bool and publishing "1".
    template <class T, typename std::enable_if<!std::is_class<T>::value, int>::type = 0>
    FngValue(T value)
    {
        _set(value, typename std::conditional<std::is_same<T, bool>::value, BoolTag,
                    typename std::conditional<std::is_floating_point<T>::value, FloatTag,
                    typename std::conditional<std::is_integral<T>::value || std::is_enum<T>::value, IntegerTag,
                                              TextTag>::type>::type>::type());
    }

    template <class T, typename std::enable_if<FngIsForeignText<T>::value || std::is_same<T, FngText>::value, int>::type = 0>
    FngValue(const T &text) : _text(text.c_str()) {}

    FngValue(double value, int decimals)
    {
        if (decimals < 0)
            decimals = 0;
        if (decimals > 6)
            decimals = 6;
        // printf on every platform: this overload never used Arduino's rounding.
        const int written = snprintf(_digits, sizeof(_digits), "%.*f", decimals, value);
        _number(written > 0 && static_cast<size_t>(written) < sizeof(_digits));
    }

    const char *c_str() const { return _text != nullptr ? _text : ""; }
    bool isNull() const { return _text == nullptr; }
    // A double too large for its digits to fit. Publishing a part of it would be
    // publishing a different number.
    bool overflowed() const { return _overflowed; }

protected:
    struct BoolTag {};
    struct FloatTag {};
    struct IntegerTag {};
    struct TextTag {};

    const char *_text = nullptr;
    bool _overflowed = false;
    char _digits[64]; // fits any float with six decimals

    void _number(bool fits)
    {
        _text = fits ? _digits : nullptr;
        _overflowed = !fits;
    }
    void _set(bool value, BoolTag) { _text = value ? "1" : "0"; }
    void _set(double value, FloatTag)
    {
        _number(fng_format_float(_digits, sizeof(_digits), value, FNG_TEXT_DECIMALS) > 0);
    }
    template <class T>
    void _set(T value, IntegerTag)
    {
        // char and enums print their number, as the int overload always did.
        _number((value < static_cast<T>(0)
                     ? fng_format_signed(_digits, sizeof(_digits), static_cast<long long>(value))
                     : fng_format_unsigned(_digits, sizeof(_digits), static_cast<unsigned long long>(value))) > 0);
    }
    void _set(const char *value, TextTag) { _text = value; }
#if defined(ARDUINO)
    void _set(const __FlashStringHelper *value, TextTag) { _text = reinterpret_cast<const char *>(value); }
#endif
    void _copy(const FngValue &other)
    {
        _overflowed = other._overflowed;
        memcpy(_digits, other._digits, sizeof(_digits));
        // Borrowed text stays borrowed; own digits must not point into other.
        _text = other._text == other._digits ? _digits : other._text;
    }
};

// A key is a text, a pin number or an Entity.
class FngKey : public FngValue
{
    template <class T>
    struct HasKey
    {
    private:
        // A key() returning by value would leave this pointing at a dead temporary.
        template <class U>
        static auto test(const U *entity) -> decltype(static_cast<const char *>(entity->key().c_str()),
                                                      std::is_lvalue_reference<decltype(entity->key())>());
        template <class>
        static std::false_type test(...);

    public:
        static const bool value = std::is_class<T>::value && decltype(test<T>(nullptr))::value;
    };

public:
    template <class T, typename std::enable_if<!std::is_class<T>::value, int>::type = 0>
    FngKey(T key) : FngValue(key) {}
    template <class T, typename std::enable_if<FngIsForeignText<T>::value || std::is_same<T, FngText>::value, int>::type = 0>
    FngKey(const T &key) : FngValue(key) {}
    template <class T, typename std::enable_if<HasKey<T>::value, int>::type = 0>
    FngKey(const T &entity) : FngValue(entity.key()) {}
};

#endif // FNG_VALUE_H
