#include "core/json.hpp"

#include <cstdlib>

namespace occam::json {

const std::string Value::kEmpty;
const Value Value::kNull;

const Value& Value::operator[](const std::string& key) const
{
    if (type_ != Type::Object)
        return kNull;
    const auto it = object_.find(key);
    return it == object_.end() ? kNull : it->second;
}

namespace {

class Parser
{
public:
    Parser(const std::string& text, std::string& error)
        : text_(text), error_(error) {}

    bool run(Value& out)
    {
        // Skip a UTF-8 byte-order mark. Windows editors add one routinely --
        // Notepad and PowerShell's utf8 encoding both do -- and a config file
        // meant to be hand-edited must not break the first time someone saves
        // it with the wrong tool.
        if (text_.size() >= 3 && static_cast<unsigned char>(text_[0]) == 0xEF
            && static_cast<unsigned char>(text_[1]) == 0xBB
            && static_cast<unsigned char>(text_[2]) == 0xBF)
            pos_ = 3;

        skipSpace();
        if (!parseValue(out))
            return false;
        skipSpace();
        if (pos_ != text_.size())
            return fail("trailing content after the top-level value");
        return true;
    }

private:
    const std::string& text_;
    std::string& error_;
    std::size_t pos_ = 0;

    bool atEnd() const { return pos_ >= text_.size(); }
    char peek() const { return text_[pos_]; }

    int line() const
    {
        int n = 1;
        for (std::size_t i = 0; i < pos_ && i < text_.size(); ++i)
            if (text_[i] == '\n')
                ++n;
        return n;
    }

    bool fail(const std::string& message)
    {
        error_ = "line " + std::to_string(line()) + ": " + message;
        return false;
    }

    void skipSpace()
    {
        while (!atEnd())
        {
            const char c = peek();
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
            {
                ++pos_;
            }
            else if (c == '/' && pos_ + 1 < text_.size() && text_[pos_ + 1] == '/')
            {
                // Not standard JSON, but a config file people hand-edit wants
                // comments, and rejecting them helps nobody.
                while (!atEnd() && peek() != '\n')
                    ++pos_;
            }
            else
            {
                break;
            }
        }
    }

    bool literal(const char* word)
    {
        const std::size_t len = std::char_traits<char>::length(word);
        if (text_.compare(pos_, len, word) != 0)
            return false;
        pos_ += len;
        return true;
    }

    bool parseValue(Value& out)
    {
        if (atEnd())
            return fail("unexpected end of input");

        switch (peek())
        {
        case '{': return parseObject(out);
        case '[': return parseArray(out);
        case '"': {
            std::string s;
            if (!parseString(s))
                return false;
            out = Value(std::move(s));
            return true;
        }
        case 't':
            if (!literal("true")) return fail("invalid literal");
            out = Value(true);
            return true;
        case 'f':
            if (!literal("false")) return fail("invalid literal");
            out = Value(false);
            return true;
        case 'n':
            if (!literal("null")) return fail("invalid literal");
            out = Value();
            return true;
        default:
            return parseNumber(out);
        }
    }

    bool parseNumber(Value& out)
    {
        const char* begin = text_.c_str() + pos_;
        char* end = nullptr;
        const double value = std::strtod(begin, &end);
        if (end == begin)
            return fail("expected a value");
        pos_ += static_cast<std::size_t>(end - begin);
        out = Value(value);
        return true;
    }

    bool parseString(std::string& out)
    {
        ++pos_;  // opening quote
        out.clear();
        while (true)
        {
            if (atEnd())
                return fail("unterminated string");
            const char c = text_[pos_++];
            if (c == '"')
                return true;
            if (c != '\\')
            {
                out.push_back(c);
                continue;
            }
            if (atEnd())
                return fail("unterminated escape");
            switch (text_[pos_++])
            {
            case '"':  out.push_back('"');  break;
            case '\\': out.push_back('\\'); break;
            case '/':  out.push_back('/');  break;
            case 'b':  out.push_back('\b'); break;
            case 'f':  out.push_back('\f'); break;
            case 'n':  out.push_back('\n'); break;
            case 'r':  out.push_back('\r'); break;
            case 't':  out.push_back('\t'); break;
            default:   return fail("unsupported escape sequence");
            }
        }
    }

    bool parseArray(Value& out)
    {
        ++pos_;  // '['
        out = Value::makeArray();
        skipSpace();
        if (!atEnd() && peek() == ']') { ++pos_; return true; }

        while (true)
        {
            skipSpace();
            Value element;
            if (!parseValue(element))
                return false;
            out.push(std::move(element));

            skipSpace();
            if (atEnd())
                return fail("unterminated array");
            const char c = text_[pos_++];
            if (c == ']')
                return true;
            if (c != ',')
                return fail("expected ',' or ']' in array");
        }
    }

    bool parseObject(Value& out)
    {
        ++pos_;  // '{'
        out = Value::makeObject();
        skipSpace();
        if (!atEnd() && peek() == '}') { ++pos_; return true; }

        while (true)
        {
            skipSpace();
            if (atEnd() || peek() != '"')
                return fail("expected a quoted key");
            std::string key;
            if (!parseString(key))
                return false;

            skipSpace();
            if (atEnd() || text_[pos_++] != ':')
                return fail("expected ':' after key");

            skipSpace();
            Value member;
            if (!parseValue(member))
                return false;
            out.set(std::move(key), std::move(member));

            skipSpace();
            if (atEnd())
                return fail("unterminated object");
            const char c = text_[pos_++];
            if (c == '}')
                return true;
            if (c != ',')
                return fail("expected ',' or '}' in object");
        }
    }
};

}  // namespace

bool parse(const std::string& text, Value& out, std::string& error)
{
    error.clear();
    return Parser(text, error).run(out);
}

}  // namespace occam::json
