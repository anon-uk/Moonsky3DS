#include "core/json.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace moonsky {

namespace {

void appendUtf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

class Parser {
public:
    Parser(const std::string& src, std::string* err)
        : src_(src), pos_(0), err_(err) {}

    bool parseRoot(JsonValue& out) {
        skipWs();
        if (!parseValue(out, 0)) return false;
        skipWs();
        if (pos_ != src_.size()) {
            setError("Trailing characters after JSON value");
            return false;
        }
        return true;
    }

private:
    const std::string& src_;
    size_t pos_;
    std::string* err_;
    static constexpr int kMaxDepth = 96;

    void setError(const std::string& msg) {
        if (err_ && err_->empty()) {
            *err_ = msg + " at offset " + std::to_string(pos_);
        }
    }

    void skipWs() {
        while (pos_ < src_.size()) {
            char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool parseValue(JsonValue& out, int depth) {
        if (depth > kMaxDepth) {
            setError("JSON nesting too deep");
            return false;
        }
        skipWs();
        if (pos_ >= src_.size()) {
            setError("Unexpected end of JSON input");
            return false;
        }
        char c = src_[pos_];
        if (c == '{') return parseObject(out, depth + 1);
        if (c == '[') return parseArray(out, depth + 1);
        if (c == '"') {
            std::string s;
            if (!parseString(s)) return false;
            out = JsonValue(std::move(s));
            return true;
        }
        if (c == 't') {
            if (src_.compare(pos_, 4, "true") == 0) {
                pos_ += 4;
                out = JsonValue(true);
                return true;
            }
            setError("Invalid token");
            return false;
        }
        if (c == 'f') {
            if (src_.compare(pos_, 5, "false") == 0) {
                pos_ += 5;
                out = JsonValue(false);
                return true;
            }
            setError("Invalid token");
            return false;
        }
        if (c == 'n') {
            if (src_.compare(pos_, 4, "null") == 0) {
                pos_ += 4;
                out = JsonValue(nullptr);
                return true;
            }
            setError("Invalid token");
            return false;
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            return parseNumber(out);
        }
        setError("Unexpected character in JSON");
        return false;
    }

    bool parseHex4(uint32_t& val) {
        if (pos_ + 4 > src_.size()) {
            setError("Incomplete \\u escape");
            return false;
        }
        val = 0;
        for (int i = 0; i < 4; ++i) {
            char c = src_[pos_++];
            val <<= 4;
            if (c >= '0' && c <= '9') val |= (c - '0');
            else if (c >= 'a' && c <= 'f') val |= (c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') val |= (c - 'A' + 10);
            else {
                setError("Invalid hex digit in \\u escape");
                return false;
            }
        }
        return true;
    }

    bool parseString(std::string& out) {
        if (pos_ >= src_.size() || src_[pos_] != '"') {
            setError("Expected '\"'");
            return false;
        }
        ++pos_;
        out.clear();
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= src_.size()) {
                    setError("Unterminated escape");
                    return false;
                }
                char esc = src_[pos_++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        uint32_t u1 = 0;
                        if (!parseHex4(u1)) return false;
                        if (u1 >= 0xD800 && u1 <= 0xDBFF) {
                            if (pos_ + 2 <= src_.size() && src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                                pos_ += 2;
                                uint32_t u2 = 0;
                                if (!parseHex4(u2)) return false;
                                if (u2 >= 0xDC00 && u2 <= 0xDFFF) {
                                    uint32_t cp = 0x10000 + (((u1 - 0xD800) << 10) | (u2 - 0xDC00));
                                    appendUtf8(out, cp);
                                } else {
                                    appendUtf8(out, 0xFFFD);
                                }
                            } else {
                                appendUtf8(out, 0xFFFD);
                            }
                        } else {
                            appendUtf8(out, u1);
                        }
                        break;
                    }
                    default:
                        setError("Unknown escape character");
                        return false;
                }
            } else {
                out.push_back(c);
            }
        }
        setError("Unterminated string");
        return false;
    }

    bool parseNumber(JsonValue& out) {
        size_t start = pos_;
        if (src_[pos_] == '-') ++pos_;
        if (pos_ >= src_.size()) {
            setError("Invalid number");
            return false;
        }
        if (src_[pos_] == '0') {
            ++pos_;
        } else if (src_[pos_] >= '1' && src_[pos_] <= '9') {
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        } else {
            setError("Invalid number");
            return false;
        }
        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') {
                setError("Invalid fractional number");
                return false;
            }
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') {
                setError("Invalid exponent");
                return false;
            }
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        }
        std::string slice = src_.substr(start, pos_ - start);
        char* endPtr = nullptr;
        double v = std::strtod(slice.c_str(), &endPtr);
        if (endPtr == slice.c_str()) {
            setError("Failed to parse number");
            return false;
        }
        out = JsonValue(v);
        return true;
    }

    bool parseArray(JsonValue& out, int depth) {
        ++pos_; // '['
        JsonValue::Array arr;
        skipWs();
        if (pos_ < src_.size() && src_[pos_] == ']') {
            ++pos_;
            out = JsonValue(std::move(arr));
            return true;
        }
        while (pos_ < src_.size()) {
            JsonValue elem;
            if (!parseValue(elem, depth)) return false;
            arr.push_back(std::move(elem));
            skipWs();
            if (pos_ >= src_.size()) {
                setError("Unterminated array");
                return false;
            }
            if (src_[pos_] == ']') {
                ++pos_;
                out = JsonValue(std::move(arr));
                return true;
            }
            if (src_[pos_] != ',') {
                setError("Expected ',' or ']' in array");
                return false;
            }
            ++pos_;
        }
        setError("Unterminated array");
        return false;
    }

    bool parseObject(JsonValue& out, int depth) {
        ++pos_; // '{'
        JsonValue::Object obj;
        skipWs();
        if (pos_ < src_.size() && src_[pos_] == '}') {
            ++pos_;
            out = JsonValue(std::move(obj));
            return true;
        }
        while (pos_ < src_.size()) {
            skipWs();
            std::string key;
            if (!parseString(key)) return false;
            skipWs();
            if (pos_ >= src_.size() || src_[pos_] != ':') {
                setError("Expected ':' after object key");
                return false;
            }
            ++pos_;
            JsonValue val;
            if (!parseValue(val, depth)) return false;
            obj[std::move(key)] = std::move(val);
            skipWs();
            if (pos_ >= src_.size()) {
                setError("Unterminated object");
                return false;
            }
            if (src_[pos_] == '}') {
                ++pos_;
                out = JsonValue(std::move(obj));
                return true;
            }
            if (src_[pos_] != ',') {
                setError("Expected ',' or '}' in object");
                return false;
            }
            ++pos_;
        }
        setError("Unterminated object");
        return false;
    }
};

void escapeString(const std::string& s, std::string& out) {
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
}

} // namespace

bool JsonValue::parse(const std::string& text, JsonValue& out, std::string* err) {
    Parser parser(text, err);
    return parser.parseRoot(out);
}

std::string JsonValue::dump(bool pretty, int indent) const {
    std::string out;
    auto addIndent = [&](int lvl) {
        if (pretty) out.append(static_cast<size_t>(lvl * 2), ' ');
    };
    switch (type_) {
        case Type::Null:
            return "null";
        case Type::Bool:
            return bool_val_ ? "true" : "false";
        case Type::Number: {
            if (!std::isfinite(num_val_)) return "0";
            double intpart = 0.0;
            if (std::modf(num_val_, &intpart) == 0.0 &&
                num_val_ >= -9007199254740992.0 && num_val_ <= 9007199254740992.0) {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(num_val_));
                return buf;
            }
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%.15g", num_val_);
            return buf;
        }
        case Type::String:
            escapeString(str_val_, out);
            return out;
        case Type::Array: {
            out.push_back('[');
            if (!arr_val_.empty()) {
                for (size_t i = 0; i < arr_val_.size(); ++i) {
                    if (i > 0) out.push_back(',');
                    if (pretty) {
                        out.push_back('\n');
                        addIndent(indent + 1);
                    }
                    out += arr_val_[i].dump(pretty, indent + 1);
                }
                if (pretty) {
                    out.push_back('\n');
                    addIndent(indent);
                }
            }
            out.push_back(']');
            return out;
        }
        case Type::Object: {
            out.push_back('{');
            if (!obj_val_.empty()) {
                bool first = true;
                for (const auto& kv : obj_val_) {
                    if (!first) out.push_back(',');
                    first = false;
                    if (pretty) {
                        out.push_back('\n');
                        addIndent(indent + 1);
                    }
                    escapeString(kv.first, out);
                    out += pretty ? ": " : ":";
                    out += kv.second.dump(pretty, indent + 1);
                }
                if (pretty) {
                    out.push_back('\n');
                    addIndent(indent);
                }
            }
            out.push_back('}');
            return out;
        }
    }
    return "null";
}

} // namespace moonsky
