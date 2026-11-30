#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace moonsky {

class JsonValue {
public:
    enum class Type {
        Null,
        Bool,
        Number,
        String,
        Array,
        Object
    };

    using Array = std::vector<JsonValue>;
    using Object = std::map<std::string, JsonValue>;

    JsonValue() : type_(Type::Null) {}
    JsonValue(std::nullptr_t) : type_(Type::Null) {}
    JsonValue(bool b) : type_(Type::Bool), bool_val_(b) {}
    JsonValue(int v) : type_(Type::Number), num_val_(static_cast<double>(v)) {}
    JsonValue(int64_t v) : type_(Type::Number), num_val_(static_cast<double>(v)) {}
    JsonValue(uint64_t v) : type_(Type::Number), num_val_(static_cast<double>(v)) {}
    JsonValue(double v) : type_(Type::Number), num_val_(v) {}
    JsonValue(const char* s) : type_(Type::String), str_val_(s ? s : "") {}
    JsonValue(std::string s) : type_(Type::String), str_val_(std::move(s)) {}
    JsonValue(Array arr) : type_(Type::Array), arr_val_(std::move(arr)) {}
    JsonValue(Object obj) : type_(Type::Object), obj_val_(std::move(obj)) {}

    static JsonValue makeArray() { return JsonValue(Array{}); }
    static JsonValue makeObject() { return JsonValue(Object{}); }

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isBool() const { return type_ == Type::Bool; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isString() const { return type_ == Type::String; }
    bool isArray() const { return type_ == Type::Array; }
    bool isObject() const { return type_ == Type::Object; }

    bool asBool(bool def = false) const { return isBool() ? bool_val_ : def; }
    double asDouble(double def = 0.0) const { return isNumber() ? num_val_ : def; }
    int64_t asInt(int64_t def = 0) const { return isNumber() ? static_cast<int64_t>(num_val_) : def; }
    const std::string& asString() const {
        static const std::string empty;
        return isString() ? str_val_ : empty;
    }
    std::string asStringOr(const std::string& def) const {
        return isString() ? str_val_ : def;
    }

    const Array& asArray() const {
        static const Array empty;
        return isArray() ? arr_val_ : empty;
    }
    Array& asArrayMut() {
        if (!isArray()) {
            type_ = Type::Array;
            arr_val_.clear();
        }
        return arr_val_;
    }

    const Object& asObject() const {
        static const Object empty;
        return isObject() ? obj_val_ : empty;
    }
    Object& asObjectMut() {
        if (!isObject()) {
            type_ = Type::Object;
            obj_val_.clear();
        }
        return obj_val_;
    }

    bool has(const std::string& key) const {
        return isObject() && obj_val_.find(key) != obj_val_.end();
    }

    const JsonValue& operator[](const std::string& key) const {
        static const JsonValue null_val;
        if (!isObject()) return null_val;
        auto it = obj_val_.find(key);
        return it != obj_val_.end() ? it->second : null_val;
    }

    JsonValue& operator[](const std::string& key) {
        if (!isObject()) {
            type_ = Type::Object;
            obj_val_.clear();
        }
        return obj_val_[key];
    }

    const JsonValue& at(size_t idx) const {
        static const JsonValue null_val;
        if (!isArray() || idx >= arr_val_.size()) return null_val;
        return arr_val_[idx];
    }

    size_t size() const {
        if (isArray()) return arr_val_.size();
        if (isObject()) return obj_val_.size();
        if (isString()) return str_val_.size();
        return 0;
    }

    void push(JsonValue v) {
        asArrayMut().push_back(std::move(v));
    }

    // Convenience typed accessors on objects
    std::string str(const std::string& key, const std::string& def = "") const {
        const auto& v = (*this)[key];
        return v.isString() ? v.asString() : def;
    }
    int64_t integer(const std::string& key, int64_t def = 0) const {
        const auto& v = (*this)[key];
        return v.isNumber() ? v.asInt() : def;
    }
    bool boolean(const std::string& key, bool def = false) const {
        const auto& v = (*this)[key];
        return v.isBool() ? v.asBool() : def;
    }

    // Parse & serialize (exception-free for -fno-exceptions on 3DS)
    static bool parse(const std::string& text, JsonValue& out, std::string* err = nullptr);
    std::string dump(bool pretty = false, int indent = 0) const;

private:
    Type type_ = Type::Null;
    bool bool_val_ = false;
    double num_val_ = 0.0;
    std::string str_val_;
    Array arr_val_;
    Object obj_val_;
};

} // namespace moonsky
