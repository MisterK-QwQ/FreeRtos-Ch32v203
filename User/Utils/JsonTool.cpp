#include "JsonTool.hpp"

#if JSON_TOOL_ENABLE_PARSE
    #include "TextTool.hpp"
#endif

#include <string.h>

namespace JsonTool {

#if JSON_TOOL_ENABLE_PARSE
namespace {

struct Cursor {
    const char *next;
    const char *end;
};

char peek(const Cursor *cursor) {
    return cursor->next == cursor->end ? '\0' : *cursor->next;
}

bool take(Cursor *cursor, char expected) {
    if (peek(cursor) != expected) return false;
    ++cursor->next;
    return true;
}

void skip_whitespace(Cursor *cursor) {
    for (;;) {
        const char ch = peek(cursor);
        if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n') return;
        ++cursor->next;
    }
}

bool is_digit(char ch) {
    return ch >= '0' && ch <= '9';
}

bool is_hex(char ch) {
    return is_digit(ch) || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
}

bool read_string(Cursor *cursor, Slice *value) {
    if (!take(cursor, '"')) return false;
    value->data = cursor->next;

    while (cursor->next != cursor->end) {
        const unsigned char ch = static_cast<unsigned char> (*cursor->next++);
        if (ch == '"') {
            value->length = static_cast<size_t>(cursor->next - value->data - 1);
            return true;
        }
        if (ch < 0x20u) return false;
        if (ch != '\\') continue;
        if (cursor->next == cursor->end) return false;

        switch (*cursor->next++) {
        case '"': case '\\': case '/': case 'b': case 'f': case 'n': case 'r': case 't':
            break;
        case 'u':
            for (unsigned i = 0; i < 4; ++i) {
                if (!is_hex(peek(cursor))) return false;
                ++cursor->next;
            }
            break;
        default:
            return false;
        }
    }
    return false;
}

bool take_digits(Cursor *cursor) {
    if (!is_digit(peek(cursor))) return false;
    do {
        ++cursor->next;
    } while (is_digit(peek(cursor)));
    return true;
}

bool read_number(Cursor *cursor) {
    take(cursor, '-');
    if (!take(cursor, '0') && !take_digits(cursor)) return false;
    if (take(cursor, '.') && !take_digits(cursor)) return false;
    if (take(cursor, 'e') || take(cursor, 'E')) {
        if (!take(cursor, '+')) take(cursor, '-');
        if (!take_digits(cursor)) return false;
    }
    return true;
}

bool take_literal(Cursor *cursor, const char *text, size_t length) {
    if (static_cast<size_t> (cursor->end - cursor->next) < length
        || memcmp(cursor->next, text, length) != 0) return false;
    cursor->next += length;
    return true;
}

bool read_value(Cursor *cursor, Type *type, Slice *value) {
    const char ch = peek(cursor);
    if (ch == '"') {
        *type = Type::String;
        return read_string(cursor, value);
    }
    value->data = cursor->next;
    if (ch == '-' || is_digit(ch)) {
        *type = Type::Number;
        if (!read_number(cursor)) return false;
    } else {
        *type = Type::Literal;
        if (!take_literal(cursor, "true", 4) && !take_literal(cursor, "false", 5)
            && !take_literal(cursor, "null", 4)) return false;
    }
    value->length = static_cast<size_t>(cursor->next - value->data);
    return true;
}

}  // namespace

bool ParseObject (Slice input, FieldVisitor visitor, void *context) {
    if (input.data == nullptr || input.length == 0 || visitor == nullptr) return false;
    Cursor cursor{input.data, input.data + input.length};
    skip_whitespace(&cursor);
    if (!take(&cursor, '{')) return false;
    skip_whitespace(&cursor);

    if (!take(&cursor, '}')) {
        for (;;) {
            Slice key, value;
            Type type;
            skip_whitespace(&cursor);
            if (!read_string(&cursor, &key)) return false;
            skip_whitespace(&cursor);
            if (!take(&cursor, ':')) return false;
            skip_whitespace(&cursor);
            if (!read_value(&cursor, &type, &value)) return false;
            visitor (context, key, type, value);
            skip_whitespace(&cursor);
            if (take(&cursor, '}')) break;
            if (!take(&cursor, ',')) return false;
        }
    }
    skip_whitespace(&cursor);
    return cursor.next == cursor.end;
}

bool ReadUint (Slice value, uint32_t &number) {
    return TextTool::Detail::ReadDecimalUint (value.data, value.length, number);
}

#endif

#if JSON_TOOL_ENABLE_WRITE
namespace {

Slice FormatUint (uint32_t number, char *end) {
    char *begin = end;
    do {
        *--begin = static_cast<char> ('0' + number % 10u);
        number /= 10u;
    } while (number != 0);
    return {begin, static_cast<size_t> (end - begin)};
}

}  // namespace

ObjectWriter::ObjectWriter (char *buffer, size_t capacity, bool pretty)
    : buffer_ (buffer), capacity_ (capacity), pretty_ (pretty) {
    (void) Clear();
}

size_t ObjectWriter::HeadLength () const {
    return pretty_ ? 3 : 1;  // "{\r\n" or "{"
}

size_t ObjectWriter::TailLength () const {
    return pretty_ ? 3 : 1;  // "\r\n}" or "}"
}

bool ObjectWriter::WriteTail () {
    if (!pretty_) return Put ('}');
    return Put ('\r') && Put ('\n') && Put ('}');
}

bool ObjectWriter::Clear () {
    length_ = 0;
    if (buffer_ == nullptr) return false;
    if (capacity_ < HeadLength() + TailLength() + 1) return false;

    if (pretty_) {
        buffer_[0] = '{';
        buffer_[1] = '\r';
        buffer_[2] = '\n';
    } else {
        buffer_[0] = '{';
    }
    length_ = HeadLength();
    if (!WriteTail()) {
        length_ = 0;
        return false;
    }
    buffer_[length_] = '\0';
    return true;
}

Slice ObjectWriter::View() const {
    if (length_ == 0) return {nullptr, 0};
    return {buffer_, length_};
}

bool ObjectWriter::AddString (Slice key, Slice value) {
    return Add (key, value, true);
}

bool ObjectWriter::AddUint (Slice key, uint32_t value) {
    char digits[10];
    return Add (key, FormatUint (value, digits + sizeof digits), false);
}

bool ObjectWriter::AddInt (Slice key, int32_t value) {
    if (value >= 0) return AddUint (key, static_cast<uint32_t> (value));

    char digits[11];
    const Slice magnitude = FormatUint (0u - static_cast<uint32_t> (value),
                                        digits + sizeof digits);
    char *start = digits + sizeof digits - magnitude.length - 1;
    *start = '-';
    return Add (key, {start, magnitude.length + 1}, false);
}

bool ObjectWriter::AddBool (Slice key, bool value) {
    return Add (key, value ? Slice{"true", 4} : Slice{"false", 5}, false);
}

bool ObjectWriter::AddNull (Slice key) {
    return Add (key, {"null", 4}, false);
}

bool ObjectWriter::AddRaw (Slice key, Slice value) {
    return Add (key, value, false);
}

bool ObjectWriter::Add (Slice key, Slice value, bool quote) {
    if (length_ == 0 || (key.data == nullptr && key.length != 0)
        || (value.data == nullptr && value.length != 0)) return false;

    const size_t originalLength = length_;
    length_ = originalLength - TailLength();
    const bool hasFields = length_ > HeadLength();

    bool ok = true;
    if (hasFields) {
        ok = Put (',');
        if (ok && pretty_) ok = Put ('\r') && Put ('\n');
    } else if (pretty_) {
        ok = true;  // head already ends with CRLF
    }
    if (ok && pretty_) ok = Put (' ') && Put (' ');

    if (ok && Write (key, true) && Put (':')
        && (pretty_ ? Put (' ') : true) && Write (value, quote) && WriteTail()) {
        buffer_[length_] = '\0';
        return true;
    }

    // Roll back to the last object that was valid and NUL-terminated.
    length_ = originalLength - TailLength();
    (void) WriteTail();
    buffer_[length_] = '\0';
    return false;
}

bool ObjectWriter::Put (char byte) {
    if (length_ >= capacity_ - 1) return false;
    buffer_[length_++] = byte;
    return true;
}

bool ObjectWriter::Write (Slice value, bool quote) {
    if (quote && !Put ('"')) return false;

    constexpr char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < value.length; ++i) {
        const auto byte = static_cast<unsigned char> (value.data[i]);
        if (quote && byte < 0x20u) {
            if (!Put ('\\') || !Put ('u') || !Put ('0') || !Put ('0')
                || !Put (hex[byte >> 4]) || !Put (hex[byte & 0xFu])) return false;
            continue;
        }
        if (quote && (byte == '"' || byte == '\\') && !Put ('\\')) return false;
        if (!Put (static_cast<char> (byte))) return false;
    }
    return !quote || Put ('"');
}

#endif

}  // namespace JsonTool
