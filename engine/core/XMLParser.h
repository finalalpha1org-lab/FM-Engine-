// ============================================================================
// FM Engine — Core: XMLParser (ported from Godot core/io/xml_parser.h, MIT)
// ----------------------------------------------------------------------------
// A streaming XML parser, ported from Godot's XMLParser, adapted to
// FM Engine.
//
//   XMLParser  — a stateful streaming XML parser that:
//               - reads XML from a file or buffer
//               - iterates through nodes (elements, text, comments, CDATA)
//               - provides attribute access
//               - supports source formats (ASCII, UTF8, UTF16, UTF32)
//
// Design notes (from Godot):
//   - Parses incrementally: read() advances to the next node.
//   - Node types: ELEMENT, ELEMENT_END, TEXT, COMMENT, CDATA, UNKNOWN.
//   - Attributes are stored per-node.
//
// FM Engine adaptation:
//   - Uses std::string / std::vector instead of Godot's String/Vector.
//   - Simplified to UTF8 only (most common case).
//   - Header-only implementation.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fm {

// Appends code point `c` as UTF-8.
inline void xmlAppendUtf8(std::string& out, std::uint32_t c) {
    if (c < 0x80) out += static_cast<char>(c);
    else if (c < 0x800) { out += static_cast<char>(0xC0 | (c >> 6)); out += static_cast<char>(0x80 | (c & 0x3F)); }
    else if (c < 0x10000) {
        out += static_cast<char>(0xE0 | (c >> 12));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c <= 0x10FFFF) {
        out += static_cast<char>(0xF0 | (c >> 18));
        out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
}

// Port of Godot String::xml_unescape (core/string/ustring.cpp): &lt; &gt;
// &amp; &quot; &apos; and numeric &#123; / &#x7B; entities. Invalid or
// unterminated entities are left as-is, like Godot.
inline std::string xmlUnescape(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    const std::size_t n = in.size();
    for (std::size_t i = 0; i < n; ++i) {
        if (in[i] != '&') { out += in[i]; continue; }
        auto is = [&](const char* ent) {
            std::size_t len = std::char_traits<char>::length(ent);
            return in.compare(i, len, ent) == 0;
        };
        if (is("&lt;")) { out += '<'; i += 3; continue; }
        if (is("&gt;")) { out += '>'; i += 3; continue; }
        if (is("&amp;")) { out += '&'; i += 4; continue; }
        if (is("&quot;")) { out += '"'; i += 5; continue; }
        if (is("&apos;")) { out += '\''; i += 5; continue; }
        if (i + 3 < n && in[i + 1] == '#') {
            const bool hex = in[i + 2] == 'x';
            std::size_t j = i + (hex ? 3 : 2);
            std::uint64_t c = 0;
            bool digits = false, overflow = false;
            for (; j < n; ++j) {
                char ch = in[j];
                int d;
                if (ch >= '0' && ch <= '9') d = ch - '0';
                else if (hex && ch >= 'a' && ch <= 'f') d = ch - 'a' + 10;
                else if (hex && ch >= 'A' && ch <= 'F') d = ch - 'A' + 10;
                else break;
                digits = true;
                c = c * (hex ? 16 : 10) + static_cast<std::uint64_t>(d);
                if (c > 0x10FFFF) { overflow = true; break; }
            }
            if (digits && !overflow && c != 0 && j < n && in[j] == ';') {
                xmlAppendUtf8(out, static_cast<std::uint32_t>(c));
                i = j;
                continue;
            }
        }
        out += '&';  // not a valid entity: keep literally
    }
    return out;
}

// Inverse of xmlUnescape for writing XML text / attribute values (Godot
// String::xml_escape(true)).
inline std::string xmlEscape(const std::string& in, bool escapeQuotes = true) {
    std::string out;
    out.reserve(in.size());
    for (char c : in) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': if (escapeQuotes) out += "&quot;"; else out += c; break;
        case '\'': if (escapeQuotes) out += "&apos;"; else out += c; break;
        default: out += c;
        }
    }
    return out;
}

class XMLParser {
public:
    enum SourceFormat {
        SOURCE_ASCII,
        SOURCE_UTF8,
        SOURCE_UTF16_BE,
        SOURCE_UTF16_LE,
        SOURCE_UTF32_BE,
        SOURCE_UTF32_LE
    };

    enum NodeType {
        NODE_NONE,
        NODE_ELEMENT,
        NODE_ELEMENT_END,
        NODE_TEXT,
        NODE_COMMENT,
        NODE_CDATA,
        NODE_UNKNOWN
    };

    enum Error {
        OK = 0,
        FAILED = 1,
        FILE_NOT_FOUND = 2,
        UNKNOWN_ERROR = 3,
        // End of input (Godot ERR_FILE_EOF). Loops of the form
        // `while (parser.read() == OK)` terminate on it.
        FILE_EOF = 4
    };

    XMLParser() = default;
    ~XMLParser() { close(); }

    Error open(const std::string& pPath) {
        close();
        std::ifstream file(pPath, std::ios::binary);
        if (!file.is_open()) return FILE_NOT_FOUND;
        std::ostringstream ss;
        ss << file.rdbuf();
        buffer_ = ss.str();
        data_ = buffer_.c_str();
        length_ = buffer_.size();
        P_ = data_;
        currentLine_ = 1;
        nodeType_ = NODE_NONE;
        return OK;
    }

    Error openBuffer(const std::vector<std::uint8_t>& pBuffer) {
        close();
        buffer_.assign(reinterpret_cast<const char*>(pBuffer.data()), pBuffer.size());
        data_ = buffer_.c_str();
        length_ = buffer_.size();
        P_ = data_;
        currentLine_ = 1;
        nodeType_ = NODE_NONE;
        return OK;
    }

    void close() {
        buffer_.clear();
        data_ = nullptr;
        P_ = nullptr;
        length_ = 0;
        nodeType_ = NODE_NONE;
        attributes_.clear();
        nodeName_.clear();
        nodeData_.clear();
        nodeOffset_ = 0;
    }

    Error read() {
        if (!data_ || P_ >= data_ + length_) {
            nodeType_ = NODE_NONE;
            nodeName_.clear();
            nodeData_.clear();
            attributes_.clear();
            return FILE_EOF;
        }

        nodeOffset_ = static_cast<std::uint64_t>(P_ - data_);
        attributes_.clear();
        nodeName_.clear();
        nodeData_.clear();
        nodeEmpty_ = true;

        // Skip whitespace between nodes. If text follows, rewind so the text
        // node keeps its leading whitespace (Godot XMLParser returns text
        // verbatim; doc XML relies on it to dedent multi-line blocks).
        const char* wsStart = P_;
        const auto wsLine = currentLine_;
        while (P_ < data_ + length_ && (*P_ == ' ' || *P_ == '\t' || *P_ == '\n' || *P_ == '\r')) {
            nextChar();
        }

        if (P_ >= data_ + length_) {
            nodeType_ = NODE_NONE;
            return FILE_EOF;
        }

        // Check for closing tag.
        if (*P_ == '<' && P_ + 1 < data_ + length_ && *(P_ + 1) == '/') {
            nodeType_ = NODE_ELEMENT_END;
            parseClosingElement();
            return OK;
        }

        // Check for comment.
        if (*P_ == '<' && P_ + 1 < data_ + length_ && *(P_ + 1) == '!' &&
            P_ + 3 < data_ + length_ && *(P_ + 2) == '-' && *(P_ + 3) == '-') {
            nodeType_ = NODE_COMMENT;
            parseComment();
            return OK;
        }

        // Check for CDATA.
        if (*P_ == '<' && P_ + 8 < data_ + length_ &&
            std::string(P_, 9) == "<![CDATA[") {
            nodeType_ = NODE_CDATA;
            parseCdata();
            return OK;
        }

        // Check for DOCTYPE.
        if (*P_ == '<' && P_ + 1 < data_ + length_ && *(P_ + 1) == '!' &&
            P_ + 9 < data_ + length_ &&
            std::string(P_, 9) == "<!DOCTYPE") {
            skipDeclaration();
            nodeType_ = NODE_UNKNOWN;
            return OK;
        }

        // Check for XML declaration.
        if (*P_ == '<' && P_ + 4 < data_ + length_ &&
            std::string(P_, 5) == "<?xml") {
            skipDeclaration();
            nodeType_ = NODE_UNKNOWN;
            return OK;
        }

        // Otherwise, it's an opening element or text.
        if (*P_ == '<') {
            nodeType_ = NODE_ELEMENT;
            parseOpeningElement();
        } else {
            // Text node.
            P_ = wsStart;
            currentLine_ = wsLine;
            nodeType_ = NODE_TEXT;
            parseText();
        }

        return OK;
    }

    NodeType getNodeType() const { return nodeType_; }
    std::string getNodeName() const { return nodeName_; }
    std::string getNodeData() const { return nodeData_; }
    std::uint64_t getNodeOffset() const { return nodeOffset_; }
    int getAttributeCount() const { return static_cast<int>(attributes_.size()); }

    std::string getAttributeName(int pIdx) const {
        if (pIdx < 0 || pIdx >= static_cast<int>(attributes_.size())) return "";
        return attributes_[pIdx].name;
    }

    std::string getAttributeValue(int pIdx) const {
        if (pIdx < 0 || pIdx >= static_cast<int>(attributes_.size())) return "";
        return attributes_[pIdx].value;
    }

    bool hasAttribute(const std::string& pName) const {
        for (const auto& attr : attributes_) {
            if (attr.name == pName) return true;
        }
        return false;
    }

    std::string getNamedAttributeValue(const std::string& pName) const {
        for (const auto& attr : attributes_) {
            if (attr.name == pName) return attr.value;
        }
        return "";
    }

    std::string getNamedAttributeValueSafe(const std::string& pName) const {
        for (const auto& attr : attributes_) {
            if (attr.name == pName) return attr.value;
        }
        return "";
    }

    bool isEmpty() const { return nodeEmpty_; }
    int getCurrentLine() const { return static_cast<int>(currentLine_); }

    // Godot XMLParser::skip_section: skips the rest of the current element,
    // including all nested children, leaving the parser on its end tag.
    void skipSection() {
        if (nodeType_ != NODE_ELEMENT || isEmpty()) return;
        int tagcount = 1;
        while (tagcount && read() == OK) {
            if (nodeType_ == NODE_ELEMENT && !isEmpty()) ++tagcount;
            else if (nodeType_ == NODE_ELEMENT_END) --tagcount;
        }
    }

private:
    // Skips a <?xml ...?> / <!DOCTYPE ...> declaration up to its closing '>',
    // ignoring quoted text and a DOCTYPE internal subset "[ <!ENTITY ...> ]".
    void skipDeclaration() {
        if (!P_) return;
        int depth = 0;
        bool inQuote = false;
        char quoteChar = 0;
        while (P_ < data_ + length_) {
            char c = *P_;
            if (inQuote) {
                if (c == quoteChar) inQuote = false;
            } else if (c == '"' || c == '\'') {
                inQuote = true;
                quoteChar = c;
            } else if (c == '[') {
                ++depth;
            } else if (c == ']') {
                if (depth > 0) --depth;
            } else if (c == '>' && depth == 0) {
                break;
            }
            nextChar();
        }
        if (P_ < data_ + length_) nextChar();  // consume '>'
    }

    struct Attribute {
        std::string name;
        std::string value;
    };

    void nextChar() {
        if (P_ < data_ + length_ && *P_ == '\n') {
            currentLine_++;
        }
        P_++;
    }

    void parseOpeningElement() {
        // Skip '<'.
        if (*P_ == '<') nextChar();

        // Read element name.
        std::string name;
        while (P_ < data_ + length_ && *P_ != ' ' && *P_ != '\t' &&
               *P_ != '\n' && *P_ != '\r' && *P_ != '>' && *P_ != '/') {
            name += *P_;
            nextChar();
        }
        nodeName_ = name;

        // Read attributes.
        while (P_ < data_ + length_ && *P_ != '>' && *P_ != '/') {
            // Skip whitespace.
            while (P_ < data_ + length_ && (*P_ == ' ' || *P_ == '\t' || *P_ == '\n' || *P_ == '\r')) {
                nextChar();
            }
            if (P_ >= data_ + length_ || *P_ == '>' || *P_ == '/') break;

            // Read attribute name.
            std::string attrName;
            while (P_ < data_ + length_ && *P_ != '=' && *P_ != ' ' &&
                   *P_ != '\t' && *P_ != '\n' && *P_ != '\r' && *P_ != '>' && *P_ != '/') {
                attrName += *P_;
                nextChar();
            }

            // Skip whitespace and '='.
            while (P_ < data_ + length_ && (*P_ == ' ' || *P_ == '\t' || *P_ == '\n' || *P_ == '\r' || *P_ == '=')) {
                nextChar();
            }

            // Skip opening quote.
            char quote = '"';
            if (P_ < data_ + length_ && (*P_ == '"' || *P_ == '\'')) {
                quote = *P_;
                nextChar();
            }

            // Read attribute value.
            std::string attrValue;
            while (P_ < data_ + length_ && *P_ != quote) {
                attrValue += *P_;
                nextChar();
            }
            if (P_ < data_ + length_ && *P_ == quote) {
                nextChar();  // skip closing quote
            }

            if (!attrName.empty()) {
                // Godot: attr.value = s.xml_unescape()
                attributes_.push_back({attrName, xmlUnescape(attrValue)});
            }
        }

        // Check for self-closing tag.
        if (P_ < data_ + length_ && *P_ == '/') {
            nextChar();
            if (P_ < data_ + length_ && *P_ == '>') {
                nextChar();
            }
            nodeEmpty_ = true;
        } else if (P_ < data_ + length_ && *P_ == '>') {
            nextChar();
            nodeEmpty_ = false;
        }
    }

    void parseClosingElement() {
        // Skip '</'.
        if (*P_ == '<') nextChar();
        if (P_ < data_ + length_ && *P_ == '/') nextChar();

        // Read element name.
        std::string name;
        while (P_ < data_ + length_ && *P_ != '>' && *P_ != ' ' &&
               *P_ != '\t' && *P_ != '\n' && *P_ != '\r') {
            name += *P_;
            nextChar();
        }
        nodeName_ = name;

        if (P_ < data_ + length_ && *P_ == '>') {
            nextChar();
        }
    }

    void parseComment() {
        // Skip '<!--'.
        for (int i = 0; i < 4; ++i) {
            if (P_ < data_ + length_) nextChar();
        }
        // Read comment content until '-->'.
        std::string content;
        while (P_ + 2 < data_ + length_ &&
               !(P_[0] == '-' && P_[1] == '-' && P_[2] == '>')) {
            content += *P_;
            nextChar();
        }
        // Skip '-->'.
        for (int i = 0; i < 3 && P_ < data_ + length_; ++i) nextChar();
        nodeData_ = content;
        nodeEmpty_ = false;
    }

    void parseCdata() {
        // Skip '<![CDATA['.
        for (int i = 0; i < 9; ++i) {
            if (P_ < data_ + length_) nextChar();
        }
        // Read CDATA content until ']]>'.
        std::string content;
        while (P_ + 2 < data_ + length_ &&
               !(P_[0] == ']' && P_[1] == ']' && P_[2] == '>')) {
            content += *P_;
            nextChar();
        }
        // Skip ']]>'.
        for (int i = 0; i < 3 && P_ < data_ + length_; ++i) nextChar();
        nodeData_ = content;
        nodeEmpty_ = false;
    }

    void parseText() {
        std::string content;
        while (P_ < data_ + length_ && *P_ != '<') {
            content += *P_;
            nextChar();
        }
        nodeData_ = xmlUnescape(content);  // Godot _set_text: xml_unescape()
        nodeEmpty_ = false;
    }

    std::string buffer_;
    const char* data_ = nullptr;
    const char* P_ = nullptr;
    std::uint64_t length_ = 0;
    std::uint64_t currentLine_ = 1;
    std::string nodeName_;
    std::string nodeData_;
    bool nodeEmpty_ = false;
    NodeType nodeType_ = NODE_NONE;
    std::uint64_t nodeOffset_ = 0;
    std::vector<Attribute> attributes_;
};

}  // namespace fm
