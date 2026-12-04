#include "json.h"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace json {

const std::string& Value::Empty() { static const std::string e; return e; }

const Value* Value::Find(std::string_view key) const
{
    if (type_ != Type::Object) return nullptr;
    for (auto& m : members_) if (m.first == key) return &m.second;
    return nullptr;
}

Value* Value::Find(std::string_view key)
{
    return const_cast<Value*>(static_cast<const Value*>(this)->Find(key));
}

Value& Value::Set(std::string key, Value v)
{
    if (type_ == Type::Null) type_ = Type::Object;
    for (auto& m : members_) if (m.first == key) { m.second = std::move(v); return m.second; }
    members_.emplace_back(std::move(key), std::move(v));
    return members_.back().second;
}

Value& Value::Push(Value v)
{
    if (type_ == Type::Null) type_ = Type::Array;
    items_.push_back(std::move(v));
    return items_.back();
}

namespace {

class Parser {
public:
    explicit Parser(std::string_view t) : s_(t) {}

    std::optional<Value> Run(std::string* error)
    {
        if (s_.size() >= 3 && (unsigned char)s_[0] == 0xEF && (unsigned char)s_[1] == 0xBB && (unsigned char)s_[2] == 0xBF)
            pos_ = 3;
        SkipWs();
        Value v;
        if (ParseValue(v, 1)) {
            SkipWs();
            if (pos_ == s_.size()) return v;
            Fail("unexpected trailing characters");
        }
        if (error) *error = err_ + " at offset " + std::to_string(errPos_);
        return std::nullopt;
    }

private:
    std::string_view s_;
    size_t pos_ = 0;
    std::string err_;
    size_t errPos_ = 0;

    bool Fail(const char* msg)
    {
        if (err_.empty()) { err_ = msg; errPos_ = pos_; }
        return false;
    }

    void SkipWs()
    {
        while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\n' || s_[pos_] == '\r')) ++pos_;
    }

    bool ParseValue(Value& out, int depth)
    {
        if (pos_ >= s_.size()) return Fail("unexpected end of input");
        char c = s_[pos_];
        switch (c) {
        case '{': return ParseObject(out, depth);
        case '[': return ParseArray(out, depth);
        case '"': { std::string str; if (!ParseString(str)) return false; out = Value::String(std::move(str)); return true; }
        case 't': if (!Literal("true")) return false; out = Value::Bool(true); return true;
        case 'f': if (!Literal("false")) return false; out = Value::Bool(false); return true;
        case 'n': if (!Literal("null")) return false; out = Value::Null(); return true;
        default:
            if (c == '-' || (c >= '0' && c <= '9')) return ParseNumber(out);
            return Fail("unexpected character");
        }
    }

    bool Literal(std::string_view word)
    {
        if (s_.substr(pos_, word.size()) != word) return Fail("invalid literal");
        pos_ += word.size();
        return true;
    }

    static bool IsDigit(char c) { return c >= '0' && c <= '9'; }

    bool ParseNumber(Value& out)
    {
        size_t start = pos_;
        if (s_[pos_] == '-') ++pos_;
        if (pos_ >= s_.size()) return Fail("invalid number");
        if (s_[pos_] == '0') ++pos_;
        else if (s_[pos_] >= '1' && s_[pos_] <= '9') { while (pos_ < s_.size() && IsDigit(s_[pos_])) ++pos_; }
        else return Fail("invalid number");
        if (pos_ < s_.size() && s_[pos_] == '.') {
            ++pos_;
            if (pos_ >= s_.size() || !IsDigit(s_[pos_])) return Fail("invalid number");
            while (pos_ < s_.size() && IsDigit(s_[pos_])) ++pos_;
        }
        if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
            if (pos_ >= s_.size() || !IsDigit(s_[pos_])) return Fail("invalid number");
            while (pos_ < s_.size() && IsDigit(s_[pos_])) ++pos_;
        }
        double d = 0;
        auto r = std::from_chars(s_.data() + start, s_.data() + pos_, d);
        if (r.ec == std::errc::result_out_of_range) return Fail("number out of range");
        if (r.ec != std::errc()) return Fail("invalid number");
        out = Value::Number(d);
        return true;
    }

    bool ParseHex4(unsigned& cp)
    {
        if (pos_ + 4 > s_.size()) return Fail("invalid \\u escape");
        cp = 0;
        for (int i = 0; i < 4; ++i) {
            char c = s_[pos_ + i];
            cp <<= 4;
            if (c >= '0' && c <= '9') cp |= (unsigned)(c - '0');
            else if (c >= 'a' && c <= 'f') cp |= (unsigned)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') cp |= (unsigned)(c - 'A' + 10);
            else return Fail("invalid \\u escape");
        }
        pos_ += 4;
        return true;
    }

    static void AppendUtf8(std::string& o, unsigned cp)
    {
        if (cp < 0x80) o += (char)cp;
        else if (cp < 0x800) { o += (char)(0xC0 | (cp >> 6)); o += (char)(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { o += (char)(0xE0 | (cp >> 12)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
        else { o += (char)(0xF0 | (cp >> 18)); o += (char)(0x80 | ((cp >> 12) & 0x3F)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
    }

    // Validates one multi-byte UTF-8 sequence at pos_ (lead byte >= 0x80) and appends it.
    bool CopyUtf8(std::string& out)
    {
        unsigned char b0 = (unsigned char)s_[pos_];
        size_t len; unsigned cp, minCp;
        if (b0 >= 0xC2 && b0 <= 0xDF) { len = 2; cp = b0 & 0x1Fu; minCp = 0x80; }
        else if (b0 >= 0xE0 && b0 <= 0xEF) { len = 3; cp = b0 & 0x0Fu; minCp = 0x800; }
        else if (b0 >= 0xF0 && b0 <= 0xF4) { len = 4; cp = b0 & 0x07u; minCp = 0x10000; }
        else return Fail("invalid UTF-8");
        if (pos_ + len > s_.size()) return Fail("invalid UTF-8");
        for (size_t i = 1; i < len; ++i) {
            unsigned char b = (unsigned char)s_[pos_ + i];
            if ((b & 0xC0) != 0x80) return Fail("invalid UTF-8");
            cp = (cp << 6) | (b & 0x3Fu);
        }
        if (cp < minCp || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return Fail("invalid UTF-8");
        out.append(s_.data() + pos_, len);
        pos_ += len;
        return true;
    }

    bool ParseString(std::string& out)
    {
        ++pos_;  // opening quote
        while (true) {
            if (pos_ >= s_.size()) return Fail("unterminated string");
            unsigned char c = (unsigned char)s_[pos_];
            if (c == '"') { ++pos_; return true; }
            if (c < 0x20) return Fail("control character in string");
            if (c >= 0x80) { if (!CopyUtf8(out)) return false; continue; }
            if (c != '\\') { out += (char)c; ++pos_; continue; }
            ++pos_;
            if (pos_ >= s_.size()) return Fail("unterminated string");
            char e = s_[pos_++];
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
                unsigned cp;
                if (!ParseHex4(cp)) return false;
                if (cp >= 0xDC00 && cp <= 0xDFFF) return Fail("lone low surrogate");
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    if (pos_ + 2 > s_.size() || s_[pos_] != '\\' || s_[pos_ + 1] != 'u') return Fail("lone high surrogate");
                    pos_ += 2;
                    unsigned lo;
                    if (!ParseHex4(lo)) return false;
                    if (lo < 0xDC00 || lo > 0xDFFF) return Fail("invalid surrogate pair");
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                }
                AppendUtf8(out, cp);
                break;
            }
            default: --pos_; return Fail("invalid escape");
            }
        }
    }

    bool ParseArray(Value& out, int depth)
    {
        if (depth > kMaxDepth) return Fail("nesting too deep");
        ++pos_;
        out = Value::Array();
        SkipWs();
        if (pos_ < s_.size() && s_[pos_] == ']') { ++pos_; return true; }
        while (true) {
            SkipWs();
            Value item;
            if (!ParseValue(item, depth + 1)) return false;
            out.items().push_back(std::move(item));
            SkipWs();
            if (pos_ >= s_.size()) return Fail("unterminated array");
            if (s_[pos_] == ',') { ++pos_; continue; }
            if (s_[pos_] == ']') { ++pos_; return true; }
            return Fail("expected ',' or ']'");
        }
    }

    bool ParseObject(Value& out, int depth)
    {
        if (depth > kMaxDepth) return Fail("nesting too deep");
        ++pos_;
        out = Value::Object();
        SkipWs();
        if (pos_ < s_.size() && s_[pos_] == '}') { ++pos_; return true; }
        while (true) {
            SkipWs();
            if (pos_ >= s_.size() || s_[pos_] != '"') return Fail("expected string key");
            std::string key;
            if (!ParseString(key)) return false;
            SkipWs();
            if (pos_ >= s_.size() || s_[pos_] != ':') return Fail("expected ':'");
            ++pos_;
            SkipWs();
            Value v;
            if (!ParseValue(v, depth + 1)) return false;
            out.members().emplace_back(std::move(key), std::move(v));
            SkipWs();
            if (pos_ >= s_.size()) return Fail("unterminated object");
            if (s_[pos_] == ',') { ++pos_; continue; }
            if (s_[pos_] == '}') { ++pos_; return true; }
            return Fail("expected ',' or '}'");
        }
    }
};

void WriteString(std::string& o, const std::string& s)
{
    o += '"';
    for (unsigned char c : s) {
        switch (c) {
        case '"': o += "\\\""; break;
        case '\\': o += "\\\\"; break;
        case '\b': o += "\\b"; break;
        case '\f': o += "\\f"; break;
        case '\n': o += "\\n"; break;
        case '\r': o += "\\r"; break;
        case '\t': o += "\\t"; break;
        default:
            if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b; }
            else o += (char)c;
        }
    }
    o += '"';
}

void WriteNumber(std::string& o, double d)
{
    if (!std::isfinite(d)) { o += "null"; return; }
    char buf[64];
    auto r = (d == std::floor(d) && std::fabs(d) < 1e15)
        ? std::to_chars(buf, buf + sizeof buf, (long long)d)
        : std::to_chars(buf, buf + sizeof buf, d);
    o.append(buf, r.ptr);
}

void WriteValue(std::string& o, const Value& v, bool indent, int level)
{
    auto nl = [&](int l) { if (indent) { o += '\n'; o.append((size_t)l * 2, ' '); } };
    switch (v.type()) {
    case Value::Type::Null: o += "null"; break;
    case Value::Type::Bool: o += v.AsBool() ? "true" : "false"; break;
    case Value::Type::Number: WriteNumber(o, v.AsNumber()); break;
    case Value::Type::String: WriteString(o, v.AsString()); break;
    case Value::Type::Array:
        if (v.items().empty()) { o += "[]"; break; }
        o += '[';
        for (size_t i = 0; i < v.items().size(); ++i) {
            if (i) o += ',';
            nl(level + 1);
            WriteValue(o, v.items()[i], indent, level + 1);
        }
        nl(level);
        o += ']';
        break;
    case Value::Type::Object:
        if (v.members().empty()) { o += "{}"; break; }
        o += '{';
        for (size_t i = 0; i < v.members().size(); ++i) {
            if (i) o += ',';
            nl(level + 1);
            WriteString(o, v.members()[i].first);
            o += indent ? ": " : ":";
            WriteValue(o, v.members()[i].second, indent, level + 1);
        }
        nl(level);
        o += '}';
        break;
    }
}

}  // namespace

std::optional<Value> Parse(std::string_view text, std::string* error)
{
    return Parser(text).Run(error);
}

std::string Write(const Value& v, bool indent)
{
    std::string o;
    WriteValue(o, v, indent, 0);
    return o;
}

}  // namespace json
