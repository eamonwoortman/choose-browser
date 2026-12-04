#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace json {

constexpr int kMaxDepth = 64;

class Value {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };
    using Member = std::pair<std::string, Value>;

    Value() = default;
    static Value Null() { return Value(); }
    static Value Bool(bool b) { Value v; v.type_ = Type::Bool; v.bool_ = b; return v; }
    static Value Number(double d) { Value v; v.type_ = Type::Number; v.number_ = d; return v; }
    static Value String(std::string s) { Value v; v.type_ = Type::String; v.string_ = std::move(s); return v; }
    static Value Array() { Value v; v.type_ = Type::Array; return v; }
    static Value Object() { Value v; v.type_ = Type::Object; return v; }

    Type type() const { return type_; }
    bool IsNull() const { return type_ == Type::Null; }
    bool IsBool() const { return type_ == Type::Bool; }
    bool IsNumber() const { return type_ == Type::Number; }
    bool IsString() const { return type_ == Type::String; }
    bool IsArray() const { return type_ == Type::Array; }
    bool IsObject() const { return type_ == Type::Object; }

    // Lenient accessors: return the fallback when the type does not match.
    bool AsBool(bool fallback = false) const { return type_ == Type::Bool ? bool_ : fallback; }
    double AsNumber(double fallback = 0) const { return type_ == Type::Number ? number_ : fallback; }
    const std::string& AsString() const { return type_ == Type::String ? string_ : Empty(); }

    const std::vector<Value>& items() const { return items_; }
    std::vector<Value>& items() { return items_; }
    const std::vector<Member>& members() const { return members_; }
    std::vector<Member>& members() { return members_; }

    // Object lookup (first match); nullptr when not an object or key missing.
    const Value* Find(std::string_view key) const;
    Value* Find(std::string_view key);

    // Object insert-or-replace, preserving first-insertion order. Turns Null into an Object.
    Value& Set(std::string key, Value v);
    // Array append. Turns Null into an Array.
    Value& Push(Value v);

private:
    static const std::string& Empty();
    Type type_ = Type::Null;
    bool bool_ = false;
    double number_ = 0;
    std::string string_;
    std::vector<Value> items_;
    std::vector<Member> members_;
};

// Parses a complete UTF-8 JSON document. Rejects trailing garbage, invalid UTF-8,
// lone surrogate escapes and nesting deeper than kMaxDepth.
std::optional<Value> Parse(std::string_view text, std::string* error = nullptr);

// Serializes with 2-space indentation (indent) or compactly.
std::string Write(const Value& v, bool indent = true);

}  // namespace json
