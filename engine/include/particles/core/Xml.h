#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace particles {

// A small XML DOM, enough for the engine's asset files: elements, attributes and text.
// Comments, processing instructions and DOCTYPE are skipped when parsing; namespaces are not
// interpreted (a prefixed name is just a name).
struct XmlElement
{
    std::string name;
    std::vector<std::pair<std::string, std::string>> attributes; // in document order
    std::vector<XmlElement> children;
    std::string text; // character data directly inside the element, concatenated
    uint32_t line = 0; // where the element starts in the parsed text, for error messages

    const std::string* FindAttribute(std::string_view attributeName) const;
    void SetAttribute(std::string_view attributeName, std::string value);

    XmlElement& AddChild(std::string childName);
    // The first child element with this name, or nullptr.
    const XmlElement* FindChild(std::string_view childName) const;
};

// The document with an XML declaration, two-space indentation and escaped values.
std::string WriteXml(const XmlElement& root);

struct XmlParseResult
{
    bool ok = false;
    XmlElement root;
    std::string error; // "line N: what went wrong" when !ok
};

XmlParseResult ParseXml(std::string_view text);

} // namespace particles
