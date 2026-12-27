#ifndef FNG_JSON_H
#define FNG_JSON_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>

namespace fng_json {

// ==== Internal helpers ====================================================

inline bool _isSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

inline const char* _skipSpace(const char* p, const char* end)
{
    while (p < end && _isSpace(*p)) p++;
    return p;
}

// Search for "KEY": pattern in JSON buffer. Returns pointer after ':' or nullptr.
// Validates context: key must be preceded by '{' or ',' (with optional whitespace).
inline const char* _findKey(const char* json, size_t len, const char* key)
{
    size_t keyLen = strlen(key);
    if (keyLen == 0) return nullptr;

    const char* end = json + len;
    for (const char* p = json; p < end; p++) {
        if (*p != '"') continue;

        // Check if this could be our key
        const char* keyStart = p + 1;
        if (keyStart + keyLen >= end) continue;
        if (keyStart[keyLen] != '"') continue;
        if (strncmp(keyStart, key, keyLen) != 0) continue;

        // Validate context: before the opening quote, scan back through whitespace
        const char* before = p;
        bool valid = (before == json);
        if (!valid) {
            before--;
            while (before > json && _isSpace(*before)) before--;
            valid = (before < json) || (*before == '{' || *before == ',');
        }
        if (!valid) continue;

        // Found key, now find ':'
        const char* afterKey = keyStart + keyLen + 1; // after closing '"'
        afterKey = _skipSpace(afterKey, end);
        if (afterKey < end && *afterKey == ':') {
            return afterKey + 1;
        }
    }
    return nullptr;
}

// Appends one code point as UTF-8. Returns false (and writes nothing) when the
// whole sequence does not fit, so a multi-byte character is never split.
inline bool _appendUtf8(uint32_t cp, char* out, size_t& w, size_t maxLen)
{
    char b[4];
    size_t n;
    if (cp < 0x80) {
        b[0] = static_cast<char>(cp); n = 1;
    } else if (cp < 0x800) {
        b[0] = static_cast<char>(0xC0 | (cp >> 6));
        b[1] = static_cast<char>(0x80 | (cp & 0x3F)); n = 2;
    } else if (cp < 0x10000) {
        b[0] = static_cast<char>(0xE0 | (cp >> 12));
        b[1] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        b[2] = static_cast<char>(0x80 | (cp & 0x3F)); n = 3;
    } else {
        b[0] = static_cast<char>(0xF0 | (cp >> 18));
        b[1] = static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        b[2] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        b[3] = static_cast<char>(0x80 | (cp & 0x3F)); n = 4;
    }
    if (w + n > maxLen - 1) return false;
    memcpy(out + w, b, n);
    w += n;
    return true;
}

// Reads the four hex digits of a \uXXXX escape. `u` points at the 'u'.
inline bool _parseHex4(const char* u, const char* end, uint32_t& value)
{
    if (end - u < 5) return false;
    value = 0;
    for (int i = 1; i <= 4; i++) {
        const char c = u[i];
        uint32_t digit;
        if (c >= '0' && c <= '9') digit = static_cast<uint32_t>(c - '0');
        else if (c >= 'a' && c <= 'f') digit = static_cast<uint32_t>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') digit = static_cast<uint32_t>(c - 'A' + 10);
        else return false;
        value = value * 16 + digit;
    }
    return true;
}

// Extract a quoted JSON string value. Decodes every standard escape, including
// \uXXXX (surrogate pairs too), into UTF-8.
// Returns number of bytes written to out (excluding null terminator), or 0 on failure.
inline size_t _extractString(const char* start, const char* end, char* out, size_t maxLen)
{
    if (maxLen == 0 || start >= end || *start != '"') return 0;
    start++; // skip opening '"'

    size_t w = 0;
    while (start < end && *start != '"') {
        if (*start == '\\' && start + 1 < end) {
            start++;
            switch (*start) {
                case '"':  if (w < maxLen - 1) out[w++] = '"';  break;
                case '\\': if (w < maxLen - 1) out[w++] = '\\'; break;
                case '/':  if (w < maxLen - 1) out[w++] = '/';  break;
                case 'n':  if (w < maxLen - 1) out[w++] = '\n'; break;
                case 't':  if (w < maxLen - 1) out[w++] = '\t'; break;
                case 'r':  if (w < maxLen - 1) out[w++] = '\r'; break;
                case 'b':  if (w < maxLen - 1) out[w++] = '\b'; break;
                case 'f':  if (w < maxLen - 1) out[w++] = '\f'; break;
                case 'u': {
                    uint32_t cp = 0;
                    if (!_parseHex4(start, end, cp)) {
                        if (w < maxLen - 1) out[w++] = 'u'; // malformed: keep the letter, as before
                        break;
                    }
                    start += 4; // now on the last hex digit
                    // A high surrogate must be followed by \uDC00-\uDFFF; combine both.
                    if (cp >= 0xD800 && cp <= 0xDBFF && end - start > 6 &&
                        start[1] == '\\' && start[2] == 'u') {
                        uint32_t low = 0;
                        if (_parseHex4(start + 2, end, low) && low >= 0xDC00 && low <= 0xDFFF) {
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                            start += 6;
                        }
                    }
                    if (cp >= 0xD800 && cp <= 0xDFFF)
                        cp = 0xFFFD;
                    _appendUtf8(cp, out, w, maxLen);
                    break;
                }
                default:   if (w < maxLen - 1) out[w++] = *start; break;
            }
        } else {
            if (w < maxLen - 1) out[w++] = *start;
        }
        start++;
    }
    out[w] = '\0';
    return w;
}

// Parse a JSON integer value.
inline int _parseInt(const char* start, const char* end, int def)
{
    if (start >= end) return def;
    start = _skipSpace(start, end);
    if (start >= end) return def;

    bool negative = false;
    if (*start == '-') { negative = true; start++; }
    if (start >= end || !isdigit(*start)) return def;

    int val = 0;
    while (start < end && isdigit(*start)) {
        val = val * 10 + (*start - '0');
        start++;
    }
    return negative ? -val : val;
}

// Parse a JSON boolean value.
inline bool _parseBool(const char* start, const char* end, bool def)
{
    if (start >= end) return def;
    start = _skipSpace(start, end);
    if (start + 4 <= end && strncmp(start, "true", 4) == 0) return true;
    if (start + 5 <= end && strncmp(start, "false", 5) == 0) return false;
    return def;
}

// Extract raw JSON value (string, number, object, array, bool, null) as a substring.
// Handles nested {} and [] by tracking depth.
// Returns pointer to start of value and sets *outLen.
inline const char* _extractRaw(const char* start, const char* end, size_t& outLen)
{
    if (start >= end) return nullptr;
    start = _skipSpace(start, end);
    if (start >= end) return nullptr;

    const char* valStart = start;
    outLen = 0;

    if (*start == '"') {
        // String: scan until closing unescaped "
        start++;
        while (start < end) {
            if (*start == '\\' && start + 1 < end) { start += 2; continue; }
            if (*start == '"') { start++; break; }
            start++;
        }
        outLen = start - valStart;
        return valStart;
    }

    if (*start == '{' || *start == '[') {
        // Object or array: track nesting depth
        char open = *start;
        char close = (open == '{') ? '}' : ']';
        int depth = 1;
        start++;
        while (start < end && depth > 0) {
            if (*start == '"') {
                // Skip strings
                start++;
                while (start < end && *start != '"') {
                    if (*start == '\\' && start + 1 < end) start++;
                    start++;
                }
                if (start < end) start++; // skip closing "
                continue;
            }
            if (*start == open) depth++;
            if (*start == close) depth--;
            start++;
        }
        outLen = start - valStart;
        return valStart;
    }

    // Number, bool, or null: scan until delimiter
    while (start < end && *start != ',' && *start != '}' && *start != ']' && !_isSpace(*start)) {
        start++;
    }
    outLen = start - valStart;
    return valStart;
}

// Escapes a string for JSON. Returns bytes written (excluding null).
// Every control character is escaped (ESC from terminal colours, \b, \f included):
// a raw one makes the whole JSON document invalid for the server.
// A multi-byte escape is written whole or not at all.
inline size_t _jsonEscape(const char* src, char* dst, size_t maxLen)
{
    if (maxLen == 0) return 0;
    static const char kHex[] = "0123456789abcdef";
    size_t w = 0;
    for (; *src; src++) {
        const unsigned char c = static_cast<unsigned char>(*src);
        char esc[6];
        size_t n = 2;
        switch (c) {
            case '"':  esc[0] = '\\'; esc[1] = '"';  break;
            case '\\': esc[0] = '\\'; esc[1] = '\\'; break;
            case '\n': esc[0] = '\\'; esc[1] = 'n';  break;
            case '\r': esc[0] = '\\'; esc[1] = 'r';  break;
            case '\t': esc[0] = '\\'; esc[1] = 't';  break;
            case '\b': esc[0] = '\\'; esc[1] = 'b';  break;
            case '\f': esc[0] = '\\'; esc[1] = 'f';  break;
            default:
                if (c < 0x20) {
                    esc[0] = '\\'; esc[1] = 'u'; esc[2] = '0'; esc[3] = '0';
                    esc[4] = kHex[c >> 4]; esc[5] = kHex[c & 0xF];
                    n = 6;
                } else {
                    esc[0] = static_cast<char>(c);
                    n = 1;
                }
                break;
        }
        if (w + n > maxLen - 1) break;
        memcpy(dst + w, esc, n);
        w += n;
    }
    dst[w] = '\0';
    return w;
}

// Room _jsonEscape() may need: two bytes per character, six for a control character.
// Counting those as two let the escape run into the end of the builder's buffer.
inline size_t _jsonEscapeBound(const char* src)
{
    size_t bound = 0;
    for (; *src; src++) bound += static_cast<unsigned char>(*src) < 0x20 ? 6 : 2;
    return bound;
}

// ==========================================================================
// Parser: works directly on a raw JSON buffer. Zero heap allocation.
// ==========================================================================
class Parser {
public:
    Parser(const char* json, size_t length)
        : _json(json), _len(length) {}

    // Check if a key exists in this JSON.
    bool has(const char* key) const {
        return _findKey(_json, _len, key) != nullptr;
    }

    // Extract a string value by key. Returns number of bytes written to out.
    // Returns 0 if key not found or value is not a string.
    size_t getString(const char* key, char* out, size_t maxLen) const {
        const char* val = _findKey(_json, _len, key);
        if (!val) return 0;
        const char* end = _json + _len;
        val = _skipSpace(val, end);
        return _extractString(val, end, out, maxLen);
    }

    // Extract an integer value by key.
    int getInt(const char* key, int def = 0) const {
        const char* val = _findKey(_json, _len, key);
        if (!val) return def;
        return _parseInt(val, _json + _len, def);
    }

    // Extract a boolean value by key.
    bool getBool(const char* key, bool def = false) const {
        const char* val = _findKey(_json, _len, key);
        if (!val) return def;
        return _parseBool(val, _json + _len, def);
    }

    // Extract raw JSON value (including nested objects/arrays) by key.
    // Returns pointer into original buffer and sets outLen. Returns nullptr if not found.
    const char* getRaw(const char* key, size_t& outLen) const {
        const char* val = _findKey(_json, _len, key);
        if (!val) return nullptr;
        return _extractRaw(val, _json + _len, outLen);
    }

    const char* data() const { return _json; }
    size_t length() const { return _len; }

private:
    const char* _json;
    size_t _len;
};

// ==========================================================================
// Builder: builds a JSON object {"k":"key","v":"val"} into a caller-owned buffer.
// Zero heap allocation. All operations work within the provided buffer.
// ==========================================================================
class Builder {
public:
    Builder(char* buffer, size_t capacity)
        : _buf(buffer), _cap(capacity), _pos(0), _first(true)
    {
        if (_cap > 0) _buf[0] = '\0';
    }

    // Add a key-value pair. Returns false if buffer is full.
    bool add(const char* key, const char* value) {
        size_t needed = 6; // "":"",
        needed += _jsonEscapeBound(key);
        needed += _jsonEscapeBound(value);
        if (!_first) needed += 1;    // comma

        if (_pos + needed >= _cap) return false;

        if (!_first) _buf[_pos++] = ',';
        _buf[_pos++] = '"';
        _pos += _jsonEscape(key, _buf + _pos, _cap - _pos);
        _buf[_pos++] = '"';
        _buf[_pos++] = ':';
        _buf[_pos++] = '"';
        _pos += _jsonEscape(value, _buf + _pos, _cap - _pos);
        _buf[_pos++] = '"';

        _first = false;
        return true;
    }

    // Add a key with raw JSON value (not escaped). Returns false if buffer is full.
    bool addRaw(const char* key, const char* rawValue) {
        size_t needed = 4; // "":"",
        needed += _jsonEscapeBound(key);
        needed += strlen(rawValue);
        if (!_first) needed += 1;    // comma

        if (_pos + needed >= _cap) return false;

        if (!_first) _buf[_pos++] = ',';
        _buf[_pos++] = '"';
        _pos += _jsonEscape(key, _buf + _pos, _cap - _pos);
        _buf[_pos++] = '"';
        _buf[_pos++] = ':';
        // Copy raw value without escaping
        size_t len = strlen(rawValue);
        memcpy(_buf + _pos, rawValue, len);
        _pos += len;

        _first = false;
        return true;
    }

    // Add an unsigned 64-bit integer as a JSON number (without quotes).
    bool add(const char* key, uint64_t value) {
        char rawValue[21]; // UINT64_MAX is 20 decimal digits plus terminator.
        snprintf(rawValue, sizeof(rawValue), "%llu", static_cast<unsigned long long>(value));
        return addRaw(key, rawValue);
    }

    // Finalize: adds closing brace and returns pointer to buffer.
    const char* build() {
        if (_pos + 2 <= _cap) {
            _buf[_pos++] = '}';
            _buf[_pos] = '\0';
        }
        return _buf;
    }

    // Start building: writes opening brace.
    void reset() {
        if (_cap > 0) {
            _buf[0] = '{';
            _pos = 1;
        }
        _first = true;
    }

    size_t length() const { return _pos; }
    bool full() const { return _pos >= _cap - 2; }

private:
    char* _buf;
    size_t _cap;
    size_t _pos;
    bool _first;
};

// ==========================================================================
// ArrayBuilder: builds a JSON array [{"k":"key","v":"val"},...] into a caller-owned buffer.
// Zero heap allocation.
// ==========================================================================
class ArrayBuilder {
public:
    ArrayBuilder(char* buffer, size_t capacity)
        : _buf(buffer), _cap(capacity), _pos(0), _count(0), _inObject(false)
    {
        if (_cap > 0) _buf[0] = '\0';
    }

    // Continues other in a buffer that holds a copy of its bytes.
    ArrayBuilder(const ArrayBuilder& other, char* buffer)
        : _buf(buffer), _cap(other._cap), _pos(other._pos), _count(other._count), _inObject(other._inObject)
    {
    }

    // Start building: writes opening bracket.
    void reset() {
        if (_cap > 1) {
            _buf[0] = '[';
            _buf[1] = '\0';
            _pos = 1;
        }
        _count = 0;
        _inObject = false;
    }

    // Add a key-value object {"k":"<key>","v":"<value>"}. Returns false if buffer is full.
    bool add(const char* key, const char* value) {
        size_t needed = 17; // {"k":"","v":""},
        needed += _jsonEscapeBound(key);
        needed += _jsonEscapeBound(value);

        if (_pos + needed >= _cap) return false;

        if (_count > 0) _buf[_pos++] = ',';
        _buf[_pos++] = '{';
        _buf[_pos++] = '"';
        _buf[_pos++] = 'k';
        _buf[_pos++] = '"';
        _buf[_pos++] = ':';
        _buf[_pos++] = '"';
        _pos += _jsonEscape(key, _buf + _pos, _cap - _pos);
        _buf[_pos++] = '"';
        _buf[_pos++] = ',';
        _buf[_pos++] = '"';
        _buf[_pos++] = 'v';
        _buf[_pos++] = '"';
        _buf[_pos++] = ':';
        _buf[_pos++] = '"';
        _pos += _jsonEscape(value, _buf + _pos, _cap - _pos);
        _buf[_pos++] = '"';
        _buf[_pos++] = '}';

        _count++;
        return true;
    }

    // Finalize: adds closing bracket and returns pointer to buffer.
    const char* build() {
        if (_pos + 2 <= _cap) {
            _buf[_pos++] = ']';
            _buf[_pos] = '\0';
        }
        return _buf;
    }

    int count() const { return _count; }

    void clear() {
        _count = 0;
        _pos = 1; // keep the opening '['
        if (_cap > 1) _buf[1] = '\0';
    }

    size_t length() const { return _pos; }
    bool full() const { return _pos >= _cap - 2; }

private:
    char* _buf;
    size_t _cap;
    size_t _pos;
    int _count;
    bool _inObject;
};

} // namespace fng_json

#endif // FNG_JSON_H
