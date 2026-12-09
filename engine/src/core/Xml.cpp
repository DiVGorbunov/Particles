#include "particles/core/Xml.h"

#include <cstdlib>
#include <optional>

namespace particles {

// ---------------------------------------------------------------------------------------------
// XmlElement
// ---------------------------------------------------------------------------------------------

const std::string* XmlElement::FindAttribute(std::string_view attributeName) const
{
    for (const auto& [key, value] : attributes)
    {
        if (key == attributeName)
        {
            return &value;
        }
    }
    return nullptr;
}

void XmlElement::SetAttribute(std::string_view attributeName, std::string value)
{
    for (auto& [key, existing] : attributes)
    {
        if (key == attributeName)
        {
            existing = std::move(value);
            return;
        }
    }
    attributes.emplace_back(std::string(attributeName), std::move(value));
}

XmlElement& XmlElement::AddChild(std::string childName)
{
    XmlElement& child = children.emplace_back();
    child.name = std::move(childName);
    return child;
}

const XmlElement* XmlElement::FindChild(std::string_view childName) const
{
    for (const XmlElement& child : children)
    {
        if (child.name == childName)
        {
            return &child;
        }
    }
    return nullptr;
}

// ---------------------------------------------------------------------------------------------
// Writing
// ---------------------------------------------------------------------------------------------

namespace {

void AppendEscaped(std::string& out, std::string_view text, bool attribute)
{
    for (const char c : text)
    {
        switch (c)
        {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"':
            out += attribute ? "&quot;" : "\"";
            break;
        case '\n':
            out += attribute ? "&#10;" : "\n";
            break;
        default: out += c; break;
        }
    }
}

void WriteElement(std::string& out, const XmlElement& element, int depth)
{
    const std::string indent(static_cast<size_t>(depth) * 2, ' ');
    out += indent;
    out += '<';
    out += element.name;
    for (const auto& [key, value] : element.attributes)
    {
        out += ' ';
        out += key;
        out += "=\"";
        AppendEscaped(out, value, true);
        out += '"';
    }

    if (element.children.empty() && element.text.empty())
    {
        out += "/>\n";
        return;
    }
    out += '>';
    if (!element.text.empty())
    {
        AppendEscaped(out, element.text, false);
    }
    if (!element.children.empty())
    {
        out += '\n';
        for (const XmlElement& child : element.children)
        {
            WriteElement(out, child, depth + 1);
        }
        out += indent;
    }
    out += "</";
    out += element.name;
    out += ">\n";
}

} // namespace

std::string WriteXml(const XmlElement& root)
{
    std::string out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    WriteElement(out, root, 0);
    return out;
}

// ---------------------------------------------------------------------------------------------
// Parsing
// ---------------------------------------------------------------------------------------------

namespace {

class XmlParser
{
public:
    explicit XmlParser(std::string_view text)
        : m_text(text)
    {
    }

    XmlParseResult Parse()
    {
        XmlParseResult result;
        SkipMisc();
        if (AtEnd() || Peek() != '<')
        {
            return Fail(result, "expected the root element");
        }
        std::optional<XmlElement> root = ParseElement();
        if (!root)
        {
            return Fail(result, m_error);
        }
        SkipMisc();
        if (!AtEnd())
        {
            return Fail(result, "unexpected content after the root element");
        }
        result.ok = true;
        result.root = std::move(*root);
        return result;
    }

private:
    static constexpr int kMaxDepth = 256;

    XmlParseResult& Fail(XmlParseResult& result, const std::string& message) const
    {
        result.ok = false;
        result.error = "line " + std::to_string(m_errorLine ? m_errorLine : m_line) + ": " + message;
        return result;
    }

    bool AtEnd() const { return m_pos >= m_text.size(); }
    char Peek(size_t offset = 0) const { return m_pos + offset < m_text.size() ? m_text[m_pos + offset] : '\0'; }
    bool StartsWith(std::string_view prefix) const { return m_text.substr(m_pos).starts_with(prefix); }

    void Advance(size_t count = 1)
    {
        for (size_t i = 0; i < count && m_pos < m_text.size(); ++i)
        {
            if (m_text[m_pos++] == '\n')
            {
                ++m_line;
            }
        }
    }

    static bool IsSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
    static bool IsNameChar(char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' ||
               c == '.' || c == ':' || static_cast<unsigned char>(c) >= 0x80;
    }

    void SkipSpaces()
    {
        while (!AtEnd() && IsSpace(Peek()))
        {
            Advance();
        }
    }

    // Skips text up to and including `terminator`; false if it never comes.
    bool SkipPast(std::string_view terminator)
    {
        const size_t found = m_text.find(terminator, m_pos);
        if (found == std::string_view::npos)
        {
            return false;
        }
        Advance(found + terminator.size() - m_pos);
        return true;
    }

    // Whitespace, comments, processing instructions and DOCTYPE outside the root element.
    void SkipMisc()
    {
        for (;;)
        {
            SkipSpaces();
            if (StartsWith("<?"))
            {
                if (!SkipPast("?>"))
                {
                    return;
                }
            }
            else if (StartsWith("<!--"))
            {
                if (!SkipPast("-->"))
                {
                    return;
                }
            }
            else if (StartsWith("<!DOCTYPE"))
            {
                if (!SkipPast(">"))
                {
                    return;
                }
            }
            else
            {
                return;
            }
        }
    }

    bool Error(std::string message)
    {
        if (m_error.empty())
        {
            m_error = std::move(message);
            m_errorLine = m_line;
        }
        return false;
    }

    bool ParseName(std::string& name)
    {
        const size_t start = m_pos;
        while (!AtEnd() && IsNameChar(Peek()))
        {
            Advance();
        }
        if (m_pos == start)
        {
            return Error("expected a name");
        }
        name.assign(m_text.substr(start, m_pos - start));
        return true;
    }

    static void AppendUtf8(std::string& out, uint32_t code)
    {
        if (code < 0x80)
        {
            out += static_cast<char>(code);
        }
        else if (code < 0x800)
        {
            out += static_cast<char>(0xC0 | (code >> 6));
            out += static_cast<char>(0x80 | (code & 0x3F));
        }
        else if (code < 0x10000)
        {
            out += static_cast<char>(0xE0 | (code >> 12));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        }
        else
        {
            out += static_cast<char>(0xF0 | (code >> 18));
            out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        }
    }

    // At '&': decodes one entity or character reference into `out`.
    bool ParseReference(std::string& out)
    {
        const size_t end = m_text.find(';', m_pos);
        if (end == std::string_view::npos || end - m_pos > 12)
        {
            return Error("unterminated entity reference");
        }
        const std::string_view entity = m_text.substr(m_pos + 1, end - m_pos - 1);
        if (entity == "amp") out += '&';
        else if (entity == "lt") out += '<';
        else if (entity == "gt") out += '>';
        else if (entity == "quot") out += '"';
        else if (entity == "apos") out += '\'';
        else if (entity.size() > 1 && entity[0] == '#')
        {
            const bool hex = entity[1] == 'x' || entity[1] == 'X';
            const std::string digits(entity.substr(hex ? 2 : 1));
            char* parsedEnd = nullptr;
            const unsigned long code = std::strtoul(digits.c_str(), &parsedEnd, hex ? 16 : 10);
            if (digits.empty() || *parsedEnd != '\0' || code == 0 || code > 0x10FFFF)
            {
                return Error("invalid character reference &" + std::string(entity) + ";");
            }
            AppendUtf8(out, static_cast<uint32_t>(code));
        }
        else
        {
            return Error("unknown entity &" + std::string(entity) + ";");
        }
        Advance(end + 1 - m_pos);
        return true;
    }

    bool ParseAttributeValue(std::string& value)
    {
        const char quote = Peek();
        if (quote != '"' && quote != '\'')
        {
            return Error("expected a quoted attribute value");
        }
        Advance();
        while (!AtEnd() && Peek() != quote)
        {
            if (Peek() == '&')
            {
                if (!ParseReference(value))
                {
                    return false;
                }
            }
            else if (Peek() == '<')
            {
                return Error("'<' in an attribute value");
            }
            else
            {
                value += Peek();
                Advance();
            }
        }
        if (AtEnd())
        {
            return Error("unterminated attribute value");
        }
        Advance(); // closing quote
        return true;
    }

    // At '<' of a start tag.
    std::optional<XmlElement> ParseElement(int depth = 0)
    {
        if (depth > kMaxDepth)
        {
            Error("elements are nested too deeply");
            return std::nullopt;
        }

        XmlElement element;
        element.line = m_line;
        Advance(); // '<'
        if (!ParseName(element.name))
        {
            return std::nullopt;
        }

        // Attributes.
        for (;;)
        {
            SkipSpaces();
            if (StartsWith("/>"))
            {
                Advance(2);
                return element;
            }
            if (Peek() == '>')
            {
                Advance();
                break;
            }
            std::string key;
            if (!ParseName(key))
            {
                return std::nullopt;
            }
            SkipSpaces();
            if (Peek() != '=')
            {
                Error("expected '=' after attribute " + key);
                return std::nullopt;
            }
            Advance();
            SkipSpaces();
            std::string value;
            if (!ParseAttributeValue(value))
            {
                return std::nullopt;
            }
            if (element.FindAttribute(key))
            {
                Error("duplicate attribute " + key);
                return std::nullopt;
            }
            element.attributes.emplace_back(std::move(key), std::move(value));
        }

        // Content up to the matching end tag.
        for (;;)
        {
            if (AtEnd())
            {
                Error("missing </" + element.name + ">");
                return std::nullopt;
            }
            if (StartsWith("</"))
            {
                Advance(2);
                std::string endName;
                if (!ParseName(endName))
                {
                    return std::nullopt;
                }
                if (endName != element.name)
                {
                    Error("</" + endName + "> does not close <" + element.name + ">");
                    return std::nullopt;
                }
                SkipSpaces();
                if (Peek() != '>')
                {
                    Error("expected '>'");
                    return std::nullopt;
                }
                Advance();
                return element;
            }
            if (StartsWith("<!--"))
            {
                if (!SkipPast("-->"))
                {
                    Error("unterminated comment");
                    return std::nullopt;
                }
            }
            else if (StartsWith("<![CDATA["))
            {
                Advance(9);
                const size_t end = m_text.find("]]>", m_pos);
                if (end == std::string_view::npos)
                {
                    Error("unterminated CDATA section");
                    return std::nullopt;
                }
                element.text.append(m_text.substr(m_pos, end - m_pos));
                Advance(end + 3 - m_pos);
            }
            else if (StartsWith("<?"))
            {
                if (!SkipPast("?>"))
                {
                    Error("unterminated processing instruction");
                    return std::nullopt;
                }
            }
            else if (Peek() == '<')
            {
                std::optional<XmlElement> child = ParseElement(depth + 1);
                if (!child)
                {
                    return std::nullopt;
                }
                element.children.push_back(std::move(*child));
            }
            else if (Peek() == '&')
            {
                if (!ParseReference(element.text))
                {
                    return std::nullopt;
                }
            }
            else
            {
                element.text += Peek();
                Advance();
            }
        }
    }

    std::string_view m_text;
    size_t m_pos = 0;
    uint32_t m_line = 1;
    std::string m_error;
    uint32_t m_errorLine = 0;
};

} // namespace

XmlParseResult ParseXml(std::string_view text)
{
    // A UTF-8 byte order mark is allowed before the declaration.
    if (text.starts_with("\xEF\xBB\xBF"))
    {
        text.remove_prefix(3);
    }
    return XmlParser(text).Parse();
}

} // namespace particles
