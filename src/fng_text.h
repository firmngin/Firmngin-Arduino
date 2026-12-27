#ifndef FNG_TEXT_H
#define FNG_TEXT_H

// FngText: the one text type of the core, identical on Arduino, pure ESP-IDF and
// the native test build. Keys, values, ids and statuses fit its inline buffer and
// never touch the heap, which is what keeps a device that runs for months from
// fragmenting its RAM. Longer text (payloads, PEM) moves to malloc, and running out
// of memory is a false return or an empty text, never an abort.
//
// C++11 only: Arduino-ESP32 2.0.x builds with gnu++11.

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <math.h>
#include <type_traits>
#include <utility>

#if defined(ARDUINO)
#include <Arduino.h>
#else
#include <string>
#endif

// Decimals of a float written without an explicit precision. Each platform keeps
// the count it has always put on the wire.
#if defined(ARDUINO)
#define FNG_TEXT_DECIMALS 2
#else
#define FNG_TEXT_DECIMALS 4
#endif

#if !defined(ARDUINO) && !defined(ESP_PLATFORM)
// Host tests flip this to make every allocation fail.
inline bool &fng_text_fail_alloc()
{
    static bool fail = false;
    return fail;
}
#endif

inline void *fng_text_realloc(void *memory, size_t bytes)
{
#if !defined(ARDUINO) && !defined(ESP_PLATFORM)
    if (fng_text_fail_alloc())
        return nullptr;
#endif
    return realloc(memory, bytes);
}

// ==== Number formatting ===================================================
// Both return the written length, or 0 when the result does not fit. A number is
// never truncated: half a number is a wrong number.

inline size_t fng_format_unsigned(char *out, size_t capacity, unsigned long long value, bool negative = false)
{
    // Not snprintf: newlib-nano, an ESP-IDF option, does not support %llu.
    char digits[20];
    size_t count = 0;
    do
    {
        digits[count++] = static_cast<char>('0' + value % 10);
        value /= 10;
    } while (value != 0);
    const size_t length = count + (negative ? 1 : 0);
    if (length + 1 > capacity)
        return 0;
    if (negative)
        *out++ = '-';
    while (count > 0)
        *out++ = digits[--count];
    *out = '\0';
    return length;
}

inline size_t fng_format_signed(char *out, size_t capacity, long long value)
{
    // Negating in unsigned arithmetic keeps LLONG_MIN defined.
    const bool negative = value < 0;
    const unsigned long long magnitude = negative ? 0ULL - static_cast<unsigned long long>(value)
                                                  : static_cast<unsigned long long>(value);
    return fng_format_unsigned(out, capacity, magnitude, negative);
}

inline size_t fng_format_float(char *out, size_t capacity, double value, int decimals)
{
    if (decimals < 0)
        decimals = 0;
#if defined(ARDUINO)
    // dtostrf rounds differently from printf and has no capacity argument, so the
    // room is checked first and the digits stay the ones Arduino always produced.
    size_t needed = 8 + static_cast<size_t>(decimals);
    if (isfinite(value))
        for (double rest = fabs(value); rest >= 10.0; rest /= 10.0)
            ++needed;
    if (needed > capacity)
        return 0;
    dtostrf(value, decimals + 2, decimals, out);
    return strlen(out);
#else
    const int written = snprintf(out, capacity, "%.*f", decimals, value);
    return written > 0 && static_cast<size_t>(written) < capacity ? static_cast<size_t>(written) : 0;
#endif
}

// ==== Text traits =========================================================

class FngText;

// Any class with c_str() and length(): Arduino's own string class, std::string.
// Matching the shape keeps both usable without naming either.
template <class T>
struct FngIsForeignText
{
private:
    template <class U>
    static auto test(const U *text) -> decltype(static_cast<const char *>(text->c_str()),
                                                static_cast<size_t>(text->length()), std::true_type());
    template <class>
    static std::false_type test(...);

public:
    static const bool value = std::is_class<T>::value && !std::is_same<T, FngText>::value &&
                              decltype(test<T>(nullptr))::value;
};

// Integers written as digits. char is a character here, as it is in a sketch.
template <class T>
struct FngIsNumber
{
    static const bool value = std::is_arithmetic<T>::value && !std::is_same<T, char>::value;
};

// ==== FngText =============================================================

class FngText
#if defined(ARDUINO)
    : public Printable // Serial.println(text) without building a temporary
#endif
{
public:
    enum : size_t
    {
        InlineCapacity = 23
    };

    // deserializeJson(doc, text) and range-for read through these.
    typedef const char *const_iterator;

    FngText() { _reset(); }
    FngText(decltype(nullptr)) : FngText() {}
    FngText(const char *text)
    {
        _reset();
        assign(text, text != nullptr ? strlen(text) : 0);
    }
    FngText(const char *data, size_t length)
    {
        _reset();
        assign(data, length);
    }
    FngText(const FngText &other)
    {
        _reset();
        assign(other.c_str(), other._length);
    }
    FngText(FngText &&other) noexcept
    {
        _reset();
        _take(other);
    }
    template <class T, typename std::enable_if<FngIsForeignText<T>::value, int>::type = 0>
    FngText(const T &text)
    {
        _reset();
        assign(text.c_str(), text.length());
    }
#if defined(ARDUINO)
    FngText(const __FlashStringHelper *text) : FngText(reinterpret_cast<const char *>(text)) {}
#endif
    explicit FngText(char value)
    {
        _reset();
        assign(&value, 1);
    }
    template <class T, typename std::enable_if<FngIsNumber<T>::value && std::is_integral<T>::value, int>::type = 0>
    explicit FngText(T value)
    {
        _reset();
        char digits[24];
        const size_t length = std::is_signed<T>::value
                                  ? fng_format_signed(digits, sizeof(digits), static_cast<long long>(value))
                                  : fng_format_unsigned(digits, sizeof(digits), static_cast<unsigned long long>(value));
        assign(digits, length);
    }
    explicit FngText(double value, int decimals = FNG_TEXT_DECIMALS)
    {
        _reset();
        char digits[330]; // the largest double has 309 integer digits
        assign(digits, fng_format_float(digits, sizeof(digits), value, decimals));
    }
    explicit FngText(float value, int decimals = FNG_TEXT_DECIMALS)
        : FngText(static_cast<double>(value), decimals) {}

    ~FngText() { _release(); }

    FngText &operator=(const FngText &other)
    {
        if (this != &other)
            assign(other.c_str(), other._length);
        return *this;
    }
    FngText &operator=(FngText &&other) noexcept
    {
        if (this != &other)
        {
            _release();
            _take(other);
        }
        return *this;
    }
    FngText &operator=(const char *text)
    {
        assign(text, text != nullptr ? strlen(text) : 0);
        return *this;
    }

#if defined(ARDUINO)
    // Compatibility with sketches: `String s = cmd.value();` and passing a text to
    // a function that takes a String. The only place the core names that type.
    operator ::String() const
    {
        ::String copy;
        copy.concat(c_str(), static_cast<unsigned int>(_length));
        return copy;
    }
    size_t printTo(Print &out) const override
    {
        return out.write(reinterpret_cast<const uint8_t *>(c_str()), _length);
    }
#else
    operator std::string() const { return std::string(c_str(), _length); }
#endif

    const char *c_str() const { return _onHeap ? _store.heap.data : _store.small; }
    const char *data() const { return c_str(); }
    size_t length() const { return _length; }
    size_t size() const { return _length; }
    bool isEmpty() const { return _length == 0; }
    bool empty() const { return _length == 0; }
    const_iterator begin() const { return c_str(); }
    const_iterator end() const { return c_str() + _length; }

    void clear()
    {
        _length = 0;
        _data()[0] = '\0';
    }

    // False when out of memory; the text is unchanged then.
    bool reserve(size_t capacity)
    {
        if (capacity == SIZE_MAX)
            return false;
        if (capacity <= _capacity())
            return true;
        char *memory = static_cast<char *>(fng_text_realloc(_onHeap ? _store.heap.data : nullptr, capacity + 1));
        if (memory == nullptr)
            return false;
        if (!_onHeap)
            memcpy(memory, _store.small, _length + 1);
        _store.heap.data = memory;
        _store.heap.capacity = capacity;
        _onHeap = true;
        return true;
    }

    // Replaces the content. Out of memory leaves an empty text: keeping the previous
    // value would present an old credential or command as the new one.
    bool assign(const char *data, size_t length)
    {
        if (data == nullptr)
            length = 0;
        // data may point into this text: it is then no longer than the capacity, so
        // nothing is reallocated under it and memmove handles the overlap.
        if (!reserve(length))
        {
            clear();
            return false;
        }
        if (length > 0)
            memmove(_data(), data, length);
        _length = length;
        _data()[length] = '\0';
        return true;
    }

    // False when out of memory; the text is unchanged then.
    bool append(const char *data, size_t length)
    {
        if (data == nullptr || length == 0)
            return true;
        const char *own = c_str();
        const bool aliased = data >= own && data <= own + _length;
        const size_t offset = aliased ? static_cast<size_t>(data - own) : 0;
        const size_t needed = _length + length;
        if (needed < _length)
            return false;
        if (needed > _capacity())
        {
            // Grow ahead so a loop of small appends does not reallocate each time,
            // but settle for the exact size when memory is short.
            const size_t ahead = _capacity() + _capacity() / 2;
            if (!(ahead > needed && reserve(ahead)) && !reserve(needed))
                return false;
        }
        memmove(_data() + _length, aliased ? _data() + offset : data, length);
        _length = needed;
        _data()[_length] = '\0';
        return true;
    }

    bool concat(const char *data, size_t length) { return append(data, length); }
    bool concat(const char *text) { return append(text, text != nullptr ? strlen(text) : 0); }
    bool concat(char value) { return append(&value, 1); }
    bool concat(const FngText &text) { return append(text.c_str(), text._length); }
    template <class T, typename std::enable_if<FngIsForeignText<T>::value, int>::type = 0>
    bool concat(const T &text)
    {
        return append(text.c_str(), text.length());
    }
    template <class T, typename std::enable_if<FngIsNumber<T>::value, int>::type = 0>
    bool concat(T value)
    {
        return concat(FngText(value));
    }
    template <class T>
    FngText &operator+=(const T &value)
    {
        concat(value);
        return *this;
    }

    char operator[](size_t index) const { return charAt(index); }
    char charAt(size_t index) const { return index < _length ? c_str()[index] : '\0'; }

    int compareTo(const char *data, size_t length) const
    {
        const size_t shared = _length < length ? _length : length;
        const int order = shared > 0 ? memcmp(c_str(), data, shared) : 0;
        if (order != 0)
            return order;
        return _length == length ? 0 : (_length < length ? -1 : 1);
    }
    bool equals(const FngText &other) const { return compareTo(other.c_str(), other._length) == 0; }
    bool equals(const char *text) const { return compareTo(text, text != nullptr ? strlen(text) : 0) == 0; }
    bool equalsIgnoreCase(const FngText &other) const
    {
        return _length == other._length && strncasecmp(c_str(), other.c_str(), _length) == 0;
    }

    bool startsWith(const FngText &prefix) const
    {
        return prefix._length <= _length && memcmp(c_str(), prefix.c_str(), prefix._length) == 0;
    }
    bool endsWith(const FngText &suffix) const
    {
        return suffix._length <= _length &&
               memcmp(c_str() + _length - suffix._length, suffix.c_str(), suffix._length) == 0;
    }

    int indexOf(char needle, size_t from = 0) const
    {
        if (from >= _length)
            return -1;
        const void *found = memchr(c_str() + from, needle, _length - from);
        return found == nullptr ? -1 : static_cast<int>(static_cast<const char *>(found) - c_str());
    }
    int indexOf(const FngText &needle, size_t from = 0) const
    {
        for (size_t i = from; i + needle._length <= _length; ++i)
            if (memcmp(c_str() + i, needle.c_str(), needle._length) == 0)
                return static_cast<int>(i);
        return -1;
    }
    int lastIndexOf(char needle) const
    {
        for (size_t i = _length; i > 0; --i)
            if (c_str()[i - 1] == needle)
                return static_cast<int>(i - 1);
        return -1;
    }
    int lastIndexOf(const FngText &needle) const
    {
        if (needle._length > _length)
            return -1;
        for (size_t i = _length - needle._length + 1; i > 0; --i)
            if (memcmp(c_str() + i - 1, needle.c_str(), needle._length) == 0)
                return static_cast<int>(i - 1);
        return -1;
    }

    // Out-of-range bounds are clamped, and reversed ones swapped, as in Arduino.
    FngText substring(size_t from, size_t to = SIZE_MAX) const
    {
        if (from > to)
            std::swap(from, to);
        if (from >= _length)
            return FngText();
        if (to > _length)
            to = _length;
        return FngText(c_str() + from, to - from);
    }

    void trim()
    {
        size_t first = 0;
        size_t last = _length;
        while (first < last && isspace(static_cast<unsigned char>(c_str()[first])))
            ++first;
        while (last > first && isspace(static_cast<unsigned char>(c_str()[last - 1])))
            --last;
        assign(c_str() + first, last - first);
    }
    void toUpperCase()
    {
        for (size_t i = 0; i < _length; ++i)
            _data()[i] = static_cast<char>(toupper(static_cast<unsigned char>(_data()[i])));
    }
    void toLowerCase()
    {
        for (size_t i = 0; i < _length; ++i)
            _data()[i] = static_cast<char>(tolower(static_cast<unsigned char>(_data()[i])));
    }

    long toInt() const { return strtol(c_str(), nullptr, 10); }
    float toFloat() const { return static_cast<float>(toDouble()); }
    double toDouble() const { return strtod(c_str(), nullptr); }

private:
    union Store
    {
        char small[InlineCapacity + 1];
        struct
        {
            char *data;
            size_t capacity;
        } heap;
    } _store;
    size_t _length : sizeof(size_t) * 8 - 1;
    size_t _onHeap : 1;

    char *_data() { return _onHeap ? _store.heap.data : _store.small; }
    size_t _capacity() const { return _onHeap ? _store.heap.capacity : static_cast<size_t>(InlineCapacity); }
    void _reset()
    {
        _onHeap = false;
        _length = 0;
        _store.small[0] = '\0';
    }
    void _release()
    {
        if (_onHeap)
            free(_store.heap.data);
        _reset();
    }
    // Expects this text to own nothing.
    void _take(FngText &other)
    {
        memcpy(&_store, &other._store, sizeof(_store));
        _length = other._length;
        _onHeap = other._onHeap;
        other._reset();
    }
};

// ==== Operators ===========================================================
// The foreign-text templates match exactly on both sides. Without them, comparing
// a text with an Arduino string is ambiguous: each converts to the other.

inline bool operator==(const FngText &a, const FngText &b) { return a.equals(b); }
inline bool operator==(const FngText &a, const char *b) { return a.equals(b); }
inline bool operator==(const char *a, const FngText &b) { return b.equals(a); }
template <class T, typename std::enable_if<FngIsForeignText<T>::value, int>::type = 0>
inline bool operator==(const FngText &a, const T &b) { return a.compareTo(b.c_str(), b.length()) == 0; }
template <class T, typename std::enable_if<FngIsForeignText<T>::value, int>::type = 0>
inline bool operator==(const T &a, const FngText &b) { return b.compareTo(a.c_str(), a.length()) == 0; }

inline bool operator!=(const FngText &a, const FngText &b) { return !(a == b); }
inline bool operator!=(const FngText &a, const char *b) { return !(a == b); }
inline bool operator!=(const char *a, const FngText &b) { return !(a == b); }
template <class T, typename std::enable_if<FngIsForeignText<T>::value, int>::type = 0>
inline bool operator!=(const FngText &a, const T &b) { return !(a == b); }
template <class T, typename std::enable_if<FngIsForeignText<T>::value, int>::type = 0>
inline bool operator!=(const T &a, const FngText &b) { return !(a == b); }

inline bool operator<(const FngText &a, const FngText &b) { return a.compareTo(b.c_str(), b.length()) < 0; }
inline bool operator>(const FngText &a, const FngText &b) { return b < a; }

// One side must already be a FngText, matched without conversion. A converting
// parameter would also take part in a sketch's own string expressions and make
// `String(n) + "x"` ambiguous.
template <class A, class B, typename std::enable_if<std::is_same<typename std::decay<A>::type, FngText>::value, int>::type = 0>
inline FngText operator+(A &&a, const B &b)
{
    FngText joined(std::forward<A>(a));
    joined += b;
    return joined;
}
template <class B, typename std::enable_if<std::is_same<B, FngText>::value, int>::type = 0>
inline FngText operator+(const char *a, const B &b)
{
    FngText joined(a);
    joined += b;
    return joined;
}
template <class A, class B, typename std::enable_if<FngIsForeignText<A>::value && std::is_same<B, FngText>::value, int>::type = 0>
inline FngText operator+(const A &a, const B &b)
{
    FngText joined(a);
    joined += b;
    return joined;
}

// ==== Topics ==============================================================

#define FNG_TOPIC_MAX 128

// Builds /{scope}/{deviceId}/{suffix}. False, with an empty out, when it does not
// fit: a truncated topic would reach another subscriber.
inline bool fng_topic(char *out, size_t capacity, const char *scope, const char *deviceId, const char *suffix)
{
    if (out == nullptr || capacity == 0)
        return false;
    out[0] = '\0';
    if (scope == nullptr || deviceId == nullptr || deviceId[0] == '\0' || suffix == nullptr)
        return false;
    const int written = snprintf(out, capacity, "/%s/%s/%s", scope, deviceId, suffix);
    if (written > 0 && static_cast<size_t>(written) < capacity)
        return true;
    out[0] = '\0';
    return false;
}

#endif // FNG_TEXT_H
