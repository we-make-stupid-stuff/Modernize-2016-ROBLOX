// ================================
// 	ROBLOX ENGINE REWRITE
//
//	SuiValue.cpp - SuiValue JSON DOM parse/toJson + value decoders.
//
//	TODOS: none
// ================================

#include "RobloxPlatform/ui/Sui.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <locale>
#include <sstream>

namespace RobloxPlatform {
namespace UI {

namespace {

// Small helpers.

bool isDigitChar(char c) { return c >= '0' && c <= '9'; }

int hexDigitValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

void appendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80u) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800u) {
        out += static_cast<char>(0xC0u | (cp >> 6));
        out += static_cast<char>(0x80u | (cp & 0x3Fu));
    } else if (cp < 0x10000u) {
        out += static_cast<char>(0xE0u | (cp >> 12));
        out += static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu));
        out += static_cast<char>(0x80u | (cp & 0x3Fu));
    } else {
        out += static_cast<char>(0xF0u | (cp >> 18));
        out += static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu));
        out += static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu));
        out += static_cast<char>(0x80u | (cp & 0x3Fu));
    }
}

// tokenToDouble: strtod primary (overflow->false), classic-locale fallback; underflow accepted.
bool tokenToDouble(const std::string& token, double& out) {
    char* end = NULL;
    const double v = std::strtod(token.c_str(), &end);
    const bool consumedAll =
        end != NULL && end == token.c_str() + token.size();
    if (consumedAll) {
        if (!std::isfinite(v)) return false;
        out = v;
        return true;
    }
    std::istringstream iss(token);
    iss.imbue(std::locale::classic());
    double parsed = 0.0;
    iss >> parsed;
    if (!iss) {
        if (parsed == 0.0) {
            out = parsed;
            return true;
        }
        return false;
    }
    if (!std::isfinite(parsed)) return false;
    out = parsed;
    return true;
}

bool doubleIsIntegralInt64(double v, int64_t& out) {
    if (!std::isfinite(v)) return false;
    if (std::floor(v) != v) return false;
    const double kMin = -9223372036854775808.0;  // -2^63, exactly representable
    const double kMaxExclusive = 9223372036854775808.0;  // 2^63
    if (v < kMin || v >= kMaxExclusive) return false;
    out = static_cast<int64_t>(v);
    return true;
}

// Strict JSON parser (RFC 8259, no extensions); depth cap 1024.

const int kMaxDepth = 1024;

struct JsonParser {
    const std::string& text;
    size_t pos;
    SuiError& error;
    bool failed;

    JsonParser(const std::string& t, SuiError& e) : text(t), pos(0), error(e), failed(false) {}

    bool fail(const std::string& message) {
        if (!failed) {
            failed = true;
            int line = 1;
            int col = 1;
            const size_t limit = pos < text.size() ? pos : text.size();
            for (size_t i = 0; i < limit; ++i) {
                if (text[i] == '\n') {
                    ++line;
                    col = 1;
                } else {
                    ++col;
                }
            }
            error = SuiError(message, line, col, "");
        }
        return false;
    }

    bool atEnd() const { return pos >= text.size(); }
    char peek() const { return atEnd() ? '\0' : text[pos]; }

    void skipWs() {
        while (!atEnd()) {
            const char c = text[pos];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                ++pos;
            } else {
                break;
            }
        }
    }

    bool consume(char c) {
        if (!atEnd() && text[pos] == c) {
            ++pos;
            return true;
        }
        return false;
    }

    bool parseHex4(uint32_t& out) {
        if (pos + 4 > text.size()) return fail("truncated \\u escape in string");
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            const int h = hexDigitValue(text[pos]);
            if (h < 0) return fail("invalid hex digit in \\u escape");
            v = (v << 4) | static_cast<uint32_t>(h);
            ++pos;
        }
        out = v;
        return true;
    }

    // Validate + copy one raw UTF-8 sequence starting at pos (lead >= 0x80).
    bool parseRawUtf8(std::string& out) {
        const unsigned char lead = static_cast<unsigned char>(text[pos]);
        size_t len = 0;
        uint32_t cp = 0;
        uint32_t minCp = 0;
        if (lead >= 0xC2 && lead <= 0xDF) {
            len = 2; cp = lead & 0x1Fu; minCp = 0x80u;
        } else if (lead >= 0xE0 && lead <= 0xEF) {
            len = 3; cp = lead & 0x0Fu; minCp = 0x800u;
        } else if (lead >= 0xF0 && lead <= 0xF4) {
            len = 4; cp = lead & 0x07u; minCp = 0x10000u;
        } else {
            return fail("invalid UTF-8 lead byte in string");
        }
        if (pos + len > text.size()) return fail("truncated UTF-8 sequence in string");
        for (size_t i = 1; i < len; ++i) {
            const unsigned char cc = static_cast<unsigned char>(text[pos + i]);
            if ((cc & 0xC0u) != 0x80u) return fail("invalid UTF-8 continuation byte in string");
            cp = (cp << 6) | static_cast<uint32_t>(cc & 0x3Fu);
        }
        if (cp < minCp) return fail("overlong UTF-8 sequence in string");
        if (cp > 0x10FFFFu) return fail("UTF-8 code point above U+10FFFF in string");
        if (cp >= 0xD800u && cp <= 0xDFFFu) return fail("UTF-8 encoded surrogate in string");
        out.append(text, pos, len);
        pos += len;
        return true;
    }

    bool parseString(std::string& out) {
        // Precondition: text[pos] == '"'.
        ++pos;
        out.clear();
        for (;;) {
            if (atEnd()) return fail("unterminated string");
            const unsigned char c = static_cast<unsigned char>(text[pos]);
            if (c == '"') {
                ++pos;
                return true;
            }
            if (c == '\\') {
                ++pos;
                if (atEnd()) return fail("unterminated escape in string");
                const char e = text[pos];
                ++pos;
                switch (e) {
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case '/': out += '/'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'u': {
                        uint32_t cp = 0;
                        if (!parseHex4(cp)) return false;
                        if (cp >= 0xD800u && cp <= 0xDBFFu) {
                            // High surrogate: a low surrogate must follow.
                            if (pos + 1 >= text.size() || text[pos] != '\\' || text[pos + 1] != 'u') {
                                return fail("lone high surrogate in string \\u escape");
                            }
                            pos += 2;
                            uint32_t lo = 0;
                            if (!parseHex4(lo)) return false;
                            if (lo < 0xDC00u || lo > 0xDFFFu) {
                                return fail("high surrogate not followed by low surrogate");
                            }
                            cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
                        } else if (cp >= 0xDC00u && cp <= 0xDFFFu) {
                            return fail("lone low surrogate in string \\u escape");
                        }
                        appendUtf8(out, cp);
                        break;
                    }
                    default:
                        return fail("invalid escape in string");
                }
            } else if (c < 0x20u) {
                return fail("unescaped control character in string");
            } else if (c < 0x80u) {
                out += static_cast<char>(c);
                ++pos;
            } else {
                if (!parseRawUtf8(out)) return false;
            }
        }
    }

    bool parseLiteral(const char* word, SuiValue& out, const SuiValue& value) {
        const size_t len = std::string(word).size();
        if (pos + len > text.size() || text.compare(pos, len, word) != 0) {
            return fail(std::string("invalid literal, expected '") + word + "'");
        }
        pos += len;
        out = value;
        return true;
    }

    bool parseNumber(SuiValue& out) {
        const size_t start = pos;
        if (peek() == '-') ++pos;
        if (atEnd()) return fail("truncated number");
        if (peek() == '0') {
            ++pos;
        } else if (peek() >= '1' && peek() <= '9') {
            while (!atEnd() && isDigitChar(text[pos])) ++pos;
        } else {
            return fail("invalid number");
        }
        bool hasFracOrExp = false;
        if (!atEnd() && text[pos] == '.') {
            hasFracOrExp = true;
            ++pos;
            if (atEnd() || !isDigitChar(text[pos])) return fail("invalid number: digit required after '.'");
            while (!atEnd() && isDigitChar(text[pos])) ++pos;
        }
        if (!atEnd() && (text[pos] == 'e' || text[pos] == 'E')) {
            hasFracOrExp = true;
            ++pos;
            if (!atEnd() && (text[pos] == '+' || text[pos] == '-')) ++pos;
            if (atEnd() || !isDigitChar(text[pos])) return fail("invalid number: digit required in exponent");
            while (!atEnd() && isDigitChar(text[pos])) ++pos;
        }
        const std::string token = text.substr(start, pos - start);
        if (!hasFracOrExp) {
            // Integer token: Int when it fits int64, else Double.
            const bool neg = token[0] == '-';
            unsigned long long mag = 0;
            bool overflow = false;
            for (size_t i = neg ? 1 : 0; i < token.size(); ++i) {
                const unsigned digit = static_cast<unsigned>(token[i] - '0');
                if (!overflow) {
                    if (mag > (std::numeric_limits<unsigned long long>::max() - digit) / 10ull) {
                        overflow = true;
                    } else {
                        mag = mag * 10ull + digit;
                    }
                }
            }
            const unsigned long long limit =
                neg ? 9223372036854775808ull : 9223372036854775807ull;
            if (!overflow && mag <= limit) {
                int64_t v = 0;
                if (neg) {
                    v = (mag == 9223372036854775808ull)
                            ? std::numeric_limits<int64_t>::min()
                            : -static_cast<int64_t>(mag);
                } else {
                    v = static_cast<int64_t>(mag);
                }
                out = SuiValue(v);
                return true;
            }
            double d = 0.0;
            if (!tokenToDouble(token, d)) return fail("number out of range");
            out = SuiValue(d);
            return true;
        }
        double d = 0.0;
        if (!tokenToDouble(token, d)) return fail("number out of range");
        int64_t iv = 0;
        if (doubleIsIntegralInt64(d, iv)) {
            out = SuiValue(iv);
        } else {
            out = SuiValue(d);
        }
        return true;
    }

    bool parseArray(SuiValue& out, int depth) {
        ++pos;  // '['
        out = SuiValue::makeArray();
        skipWs();
        if (consume(']')) return true;
        for (;;) {
            SuiValue elem;
            if (!parseValue(elem, depth + 1)) return false;
            out.arrayPush(elem);
            skipWs();
            if (consume(',')) {
                skipWs();
                continue;
            }
            if (consume(']')) return true;
            return fail("expected ',' or ']' in array");
        }
    }

    bool parseObject(SuiValue& out, int depth) {
        ++pos;  // '{'
        out = SuiValue::makeObject();
        skipWs();
        if (consume('}')) return true;
        for (;;) {
            skipWs();
            if (atEnd() || text[pos] != '"') return fail("expected string key in object");
            std::string key;
            if (!parseString(key)) return false;
            skipWs();
            if (!consume(':')) return fail("expected ':' after object key");
            skipWs();
            SuiValue val;
            if (!parseValue(val, depth + 1)) return false;
            out.objectSet(key, val);  // duplicate keys: last wins
            skipWs();
            if (consume(',')) continue;
            if (consume('}')) return true;
            return fail("expected ',' or '}' in object");
        }
    }

    bool parseValue(SuiValue& out, int depth) {
        if (depth > kMaxDepth) return fail("JSON nesting too deep");
        if (atEnd()) return fail("unexpected end of JSON text");
        const char c = text[pos];
        if (c == '{') return parseObject(out, depth);
        if (c == '[') return parseArray(out, depth);
        if (c == '"') {
            std::string s;
            if (!parseString(s)) return false;
            out = SuiValue(s);
            return true;
        }
        if (c == 't') return parseLiteral("true", out, SuiValue(true));
        if (c == 'f') return parseLiteral("false", out, SuiValue(false));
        if (c == 'n') return parseLiteral("null", out, SuiValue());
        if (c == '-' || isDigitChar(c)) return parseNumber(out);
        return fail("unexpected character in JSON text");
    }
};

// Serializer helpers.

void appendEscapedString(std::string& out, const std::string& s) {
    out += '"';
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20u) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
                break;
        }
    }
    out += '"';
}

std::string formatDouble(double v) {
    if (!std::isfinite(v)) return "null";
    if (v == 0.0) return std::signbit(v) ? "-0.0" : "0.0";
    char buf[64];
    buf[0] = '\0';
    for (int prec = 1; prec <= 17; ++prec) {
        std::snprintf(buf, sizeof(buf), "%.*g", prec, v);
        if (std::strtod(buf, NULL) == v) break;
    }
    std::string s(buf);
    if (s.find_first_of(".eE") == std::string::npos) s += ".0";
    return s;
}

void appendIndent(std::string& out, int spaces) {
    if (spaces > 0) out.append(static_cast<size_t>(spaces), ' ');
}

// levelSpaces = indentation of the current container's closing bracket.
void writeValue(std::string& out, const SuiValue& v, bool pretty, int step, int levelSpaces) {
    switch (v.type()) {
        case SuiValueType::Null:
            out += "null";
            return;
        case SuiValueType::Bool:
            out += v.asBool() ? "true" : "false";
            return;
        case SuiValueType::Int: {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(v.asInt()));
            out += buf;
            return;
        }
        case SuiValueType::Double:
            out += formatDouble(v.asDouble());
            return;
        case SuiValueType::String:
            appendEscapedString(out, v.asString());
            return;
        case SuiValueType::Array: {
            const SuiArray& arr = v.asArray();
            if (arr.empty()) {
                out += "[]";
                return;
            }
            out += '[';
            for (size_t i = 0; i < arr.size(); ++i) {
                if (i > 0) out += ',';
                if (pretty) {
                    out += '\n';
                    appendIndent(out, levelSpaces + step);
                }
                writeValue(out, arr[i], pretty, step, levelSpaces + step);
            }
            if (pretty) {
                out += '\n';
                appendIndent(out, levelSpaces);
            }
            out += ']';
            return;
        }
        case SuiValueType::Object: {
            const SuiObject& obj = v.asObject();
            if (obj.empty()) {
                out += "{}";
                return;
            }
            out += '{';
            bool first = true;
            for (SuiObject::const_iterator it = obj.begin(); it != obj.end(); ++it) {
                if (!first) out += ',';
                first = false;
                if (pretty) {
                    out += '\n';
                    appendIndent(out, levelSpaces + step);
                }
                appendEscapedString(out, it->first);
                out += ':';
                if (pretty) out += ' ';
                writeValue(out, it->second, pretty, step, levelSpaces + step);
            }
            if (pretty) {
                out += '\n';
                appendIndent(out, levelSpaces);
            }
            out += '}';
            return;
        }
    }
}

bool doubleEqualsInt(double d, int64_t iv) {
    int64_t asInt = 0;
    if (!doubleIsIntegralInt64(d, asInt)) return false;
    return asInt == iv;
}

}  // namespace

// SuiValue mutation / comparison.

void SuiValue::arrayPush(const SuiValue& value) {
    if (type_ != SuiValueType::Array) *this = makeArray();
    array_.push_back(value);
}

void SuiValue::objectSet(const std::string& key, const SuiValue& value) {
    if (type_ != SuiValueType::Object) *this = makeObject();
    object_[key] = value;
}

bool SuiValue::operator==(const SuiValue& other) const {
    if (isNumber() && other.isNumber()) {
        if (type_ == SuiValueType::Int && other.type_ == SuiValueType::Int) {
            return int_ == other.int_;
        }
        if (type_ == SuiValueType::Double && other.type_ == SuiValueType::Double) {
            return double_ == other.double_;
        }
        if (type_ == SuiValueType::Int) return doubleEqualsInt(other.double_, int_);
        return doubleEqualsInt(double_, other.int_);
    }
    if (type_ != other.type_) return false;
    switch (type_) {
        case SuiValueType::Null: return true;
        case SuiValueType::Bool: return bool_ == other.bool_;
        case SuiValueType::Int: return int_ == other.int_;
        case SuiValueType::Double: return double_ == other.double_;
        case SuiValueType::String: return string_ == other.string_;
        case SuiValueType::Array: return array_ == other.array_;
        case SuiValueType::Object: return object_ == other.object_;
    }
    return false;
}

// Parse / serialize entry points.

bool SuiValue::parse(const std::string& text, SuiValue& out, SuiError& error) {
    JsonParser parser(text, error);
    // Skip one leading UTF-8 BOM (see file comment).
    if (text.size() >= 3 &&
        static_cast<unsigned char>(text[0]) == 0xEFu &&
        static_cast<unsigned char>(text[1]) == 0xBBu &&
        static_cast<unsigned char>(text[2]) == 0xBFu) {
        parser.pos = 3;
    }
    parser.skipWs();
    SuiValue result;
    bool ok = false;
    if (parser.atEnd()) {
        parser.fail("empty JSON text");
    } else if (parser.parseValue(result, 0)) {
        parser.skipWs();
        if (!parser.atEnd()) {
            parser.fail("trailing characters after JSON value");
        } else {
            ok = true;
        }
    }
    if (!ok) {
        out = SuiValue();
        return false;
    }
    out = result;
    error = SuiError();
    return true;
}

bool suiParseJson(const std::string& text, SuiValue& out, SuiError& error) {
    return SuiValue::parse(text, out, error);
}

std::string SuiValue::toJson(int indent) const {
    std::string out;
    if (indent < 0) {
        writeValue(out, *this, false, 0, 0);
    } else {
        const int step = (indent == 0) ? 2 : indent;
        writeValue(out, *this, true, step, 0);
    }
    return out;
}

// parseHex: "#RGB"/"#RRGGBB"/"#AARRGGBB" (alpha first); failure leaves out unchanged.

bool SuiColor::parseHex(const std::string& text, SuiColor& out) {
    if (text.size() < 2 || text[0] != '#') return false;
    const std::string hex = text.substr(1);
    int nibbles[8];
    for (size_t i = 0; i < hex.size(); ++i) {
        nibbles[i] = hexDigitValue(hex[i]);
        if (nibbles[i] < 0) return false;
    }
    SuiColor result;
    if (hex.size() == 3) {  // #RGB
        result.r = static_cast<uint8_t>(nibbles[0] * 17);
        result.g = static_cast<uint8_t>(nibbles[1] * 17);
        result.b = static_cast<uint8_t>(nibbles[2] * 17);
        result.a = 255;
    } else if (hex.size() == 6) {  // #RRGGBB
        result.r = static_cast<uint8_t>(nibbles[0] * 16 + nibbles[1]);
        result.g = static_cast<uint8_t>(nibbles[2] * 16 + nibbles[3]);
        result.b = static_cast<uint8_t>(nibbles[4] * 16 + nibbles[5]);
        result.a = 255;
    } else if (hex.size() == 8) {  // #AARRGGBB
        result.a = static_cast<uint8_t>(nibbles[0] * 16 + nibbles[1]);
        result.r = static_cast<uint8_t>(nibbles[2] * 16 + nibbles[3]);
        result.g = static_cast<uint8_t>(nibbles[4] * 16 + nibbles[5]);
        result.b = static_cast<uint8_t>(nibbles[6] * 16 + nibbles[7]);
    } else {
        return false;
    }
    out = result;
    return true;
}

// fontFromValue: decode over base; non-object/wrong-typed keys keep base fields.

SuiFont SuiFont::fontFromValue(const SuiValue& value, const SuiFont& base) {
    SuiFont result = base;
    if (!value.isObject()) return result;
    const SuiValue* v = value.find("family");
    if (v && v->isString()) result.family = v->asString();
    v = value.find("pixelSize");
    if (v && v->isNumber()) result.pixelSize = static_cast<int>(v->asInt(result.pixelSize));
    v = value.find("weight");
    if (v && v->isNumber()) {
        result.weight = static_cast<SuiFontWeight>(v->asInt(static_cast<int64_t>(result.weight)));
    }
    v = value.find("italic");
    if (v && v->isBool()) result.italic = v->asBool(result.italic);
    v = value.find("bold");
    if (v && v->isBool()) result.bold = v->asBool(result.bold);
    return result;
}

// Layout decoders: missing keys default; malformed known key -> false, out unchanged.

bool SuiAnchor::fromValue(const SuiValue& value, SuiAnchor& out) {
    if (!value.isObject()) return false;
    SuiAnchor result;
    const char* keys[4] = {"left", "top", "right", "bottom"};
    int* fields[4] = {&result.left, &result.top, &result.right, &result.bottom};
    for (int i = 0; i < 4; ++i) {
        const SuiValue* v = value.find(keys[i]);
        if (!v) continue;
        if (!v->isNumber()) return false;
        *fields[i] = static_cast<int>(v->asInt(*fields[i]));
    }
    out = result;
    return true;
}

bool SuiBoxLayout::fromValue(const SuiValue& value, SuiBoxLayout& out) {
    if (!value.isObject()) return false;
    SuiBoxLayout result;
    const SuiValue* v = value.find("orientation");
    if (v) {
        if (!v->isString()) return false;
        if (v->asString() == "vertical") {
            result.orientation = SuiOrientation::Vertical;
        } else if (v->asString() == "horizontal") {
            result.orientation = SuiOrientation::Horizontal;
        } else {
            return false;
        }
    }
    v = value.find("spacing");
    if (v) {
        if (!v->isNumber()) return false;
        result.spacing = static_cast<int>(v->asInt(result.spacing));
    }
    v = value.find("margins");
    if (v) {
        if (!v->isArray() || v->size() != 4) return false;
        int m[4] = {0, 0, 0, 0};
        for (int i = 0; i < 4; ++i) {
            const SuiValue* e = v->at(i);
            if (!e || !e->isNumber()) return false;
            m[i] = static_cast<int>(e->asInt(0));
        }
        result.margins = SuiMargins(m[0], m[1], m[2], m[3]);
    }
    out = result;
    return true;
}

bool SuiBoxItem::fromValue(const SuiValue& value, SuiBoxItem& out) {
    if (!value.isObject()) return false;
    SuiBoxItem result;
    const SuiValue* v = value.find("weight");
    if (v) {
        if (!v->isNumber()) return false;
        result.weight = static_cast<int>(v->asInt(result.weight));
    }
    v = value.find("align");
    if (v) {
        if (!v->isString()) return false;
        const std::string& a = v->asString();
        if (a == "start") {
            result.align = SuiAlign::Start;
        } else if (a == "center") {
            result.align = SuiAlign::Center;
        } else if (a == "end") {
            result.align = SuiAlign::End;
        } else if (a == "stretch") {
            result.align = SuiAlign::Stretch;
        } else {
            return false;
        }
    }
    out = result;
    return true;
}

} // namespace UI
} // namespace RobloxPlatform
