#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace occam::json {

/// A parsed JSON value.
///
/// Deliberately a small hand-rolled subset rather than a dependency: the config
/// is a flat object of objects, and this keeps the project free of third-party
/// libraries the way the probe harness is. It handles the whole JSON grammar
/// apart from \u escapes, which a config file has no need for.
class Value
{
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Value() = default;
    explicit Value(bool b) : type_(Type::Bool), bool_(b) {}
    explicit Value(double n) : type_(Type::Number), number_(n) {}
    explicit Value(std::string s) : type_(Type::String), string_(std::move(s)) {}

    static Value makeArray() { Value v; v.type_ = Type::Array; return v; }
    static Value makeObject() { Value v; v.type_ = Type::Object; return v; }

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isObject() const { return type_ == Type::Object; }
    bool isArray() const { return type_ == Type::Array; }

    bool asBool(bool fallback = false) const
    {
        return type_ == Type::Bool ? bool_ : fallback;
    }
    double asNumber(double fallback = 0.0) const
    {
        return type_ == Type::Number ? number_ : fallback;
    }
    const std::string& asString(const std::string& fallback = kEmpty) const
    {
        return type_ == Type::String ? string_ : fallback;
    }

    const std::vector<Value>& items() const { return array_; }
    const std::map<std::string, Value>& members() const { return object_; }

    /// Object lookup. Returns a null Value when absent, so callers can chain
    /// without checking at every step.
    const Value& operator[](const std::string& key) const;

    bool contains(const std::string& key) const
    {
        return type_ == Type::Object && object_.count(key) != 0;
    }

    void push(Value v) { array_.push_back(std::move(v)); }
    void set(std::string key, Value v) { object_.emplace(std::move(key), std::move(v)); }

private:
    static const std::string kEmpty;
    static const Value kNull;

    Type type_ = Type::Null;
    bool bool_ = false;
    double number_ = 0.0;
    std::string string_;
    std::vector<Value> array_;
    std::map<std::string, Value> object_;
};

/// Parse `text`. On failure returns false and puts a message with a line number
/// in `error` -- a config typo should say where, not just fail.
bool parse(const std::string& text, Value& out, std::string& error);

}  // namespace occam::json
