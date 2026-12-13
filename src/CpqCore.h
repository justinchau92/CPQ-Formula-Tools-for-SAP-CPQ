// CpqCore.h - SAP CPQ formula parser, formatter, compactor (portable, no Windows deps)
#pragma once
#include <string>
#include <vector>
#include <stdexcept>
#include <cctype>
#include <cstring>

namespace cpq {

enum class Kind { Seq, Func, If, Tag, Text };

struct Node {
    Kind kind = Kind::Seq;
    std::string name;            // function name (Func/If)
    std::string text;            // Tag / Text content
    size_t start = 0, end = 0;   // byte range in source [start, end)
    std::vector<Node> kids;      // Seq: items; Func: args (Seq); If: cond, then, [else] (Seq)
};

struct ParseError : std::runtime_error {
    size_t pos;
    ParseError(size_t p, const std::string& m) : std::runtime_error(m), pos(p) {}
};

inline bool hasNewline(const std::string& s) {
    return s.find('\n') != std::string::npos || s.find('\r') != std::string::npos;
}

class Parser {
public:
    explicit Parser(const std::string& s) : src(s) {}

    Node parse() {
        Node root = parseSeq("");
        if (p < src.size())
            throw ParseError(p, std::string("Unexpected '") + src[p] + "'");
        root.start = 0; root.end = src.size();
        return root;
    }

private:
    const std::string& src;
    size_t p = 0;

    bool at(const char* lit) const { return src.compare(p, strlen(lit), lit) == 0; }

    // Try to read "[NAME]" at p; returns name or "" (does not move p on failure)
    std::string peekBracketName(size_t& after) const {
        if (p >= src.size() || src[p] != '[') return "";
        size_t q = p + 1;
        while (q < src.size() && (isalnum((unsigned char)src[q]) || src[q] == '_')) q++;
        if (q == p + 1 || q >= src.size() || src[q] != ']') return "";
        after = q + 1;
        return src.substr(p + 1, q - p - 1);
    }

    void skipWs() { while (p < src.size() && isspace((unsigned char)src[p])) p++; }

    void expect(char c, const char* ctx) {
        if (p >= src.size() || src[p] != c)
            throw ParseError(p, std::string("Expected '") + c + "' " + ctx +
                             (p >= src.size() ? " but reached end of text" : std::string(" but found '") + src[p] + "'"));
        p++;
    }

    static void addText(Node& seq, const std::string& raw, size_t s, size_t e) {
        // Drop formatting whitespace (runs containing newlines) at the edges.
        size_t a = 0, b = raw.size();
        size_t ta = 0; while (ta < b && isspace((unsigned char)raw[ta])) ta++;
        if (hasNewline(raw.substr(0, ta))) a = ta;
        size_t tb = b; while (tb > a && isspace((unsigned char)raw[tb - 1])) tb--;
        if (hasNewline(raw.substr(tb))) b = tb;
        if (a >= b) return;
        Node t; t.kind = Kind::Text; t.text = raw.substr(a, b - a); t.start = s + a; t.end = s + b;
        seq.kids.push_back(t);
    }

    // stops: characters that end this sequence at the current nesting level
    Node parseSeq(const char* stops) {
        Node seq; seq.kind = Kind::Seq; seq.start = p;
        std::string buf; size_t bufStart = p;
        auto flush = [&]() { if (!buf.empty()) addText(seq, buf, bufStart, bufStart + buf.size()); buf.clear(); };
        while (p < src.size()) {
            char c = src[p];
            if (strchr(stops, c) && c) break;
            if (c == '<' && p + 1 < src.size() && src[p + 1] == '*') { flush(); seq.kids.push_back(parseTag()); bufStart = p; continue; }
            size_t after = 0; std::string nm = peekBracketName(after);
            if (!nm.empty()) {
                if (nm == "ENDIF") break;               // handled by IF
                flush(); seq.kids.push_back(parseFunc(nm, after)); bufStart = p; continue;
            }
            if (buf.empty()) bufStart = p;
            buf += c; p++;
        }
        flush();
        seq.end = p;
        return seq;
    }

    Node parseTag() {
        Node t; t.kind = Kind::Tag; t.start = p;
        int depth = 0;
        while (p < src.size()) {
            if (at("<*")) { depth++; p += 2; continue; }
            if (at("*>")) { depth--; p += 2; if (depth == 0) break; continue; }
            p++;
        }
        if (depth != 0) throw ParseError(t.start, "Unclosed <* ... *> tag");
        t.end = p; t.text = src.substr(t.start, t.end - t.start);
        return t;
    }

    Node parseFunc(const std::string& nm, size_t after) {
        Node f; f.start = p; f.name = nm;
        p = after;
        if (nm == "IF") {
            f.kind = Kind::If;
            expect('(', "after [IF]");
            f.kids.push_back(parseSeq(")"));
            expect(')', "to close the [IF] condition");
            skipWs(); expect('{', "to start the [IF] THEN block");
            f.kids.push_back(parseSeq("}"));
            expect('}', "to close the [IF] THEN block");
            skipWs();
            if (p < src.size() && src[p] == '{') {
                p++;
                f.kids.push_back(parseSeq("}"));
                expect('}', "to close the [IF] ELSE block");
                skipWs();
            }
            if (!at("[ENDIF]")) throw ParseError(p, "Expected [ENDIF] for the [IF] that starts at position " + std::to_string(f.start + 1));
            p += 7;
        } else {
            f.kind = Kind::Func;
            if (p < src.size() && src[p] == '(') {
                p++;
                while (true) {
                    f.kids.push_back(parseSeq(",)"));
                    if (p >= src.size()) throw ParseError(f.start, "[" + nm + "]( is never closed with ')'");
                    if (src[p] == ',') { p++; continue; }
                    p++; break; // ')'
                }
            }
        }
        f.end = p;
        return f;
    }
};

// ---------------------------------------------------------------- formatting

inline std::string inl(const Node& n);
inline std::string inlSeq(const Node& s) { std::string r; for (auto& k : s.kids) r += inl(k); return r; }
inline std::string inl(const Node& n) {
    switch (n.kind) {
    case Kind::Seq:  return inlSeq(n);
    case Kind::Text: case Kind::Tag: return n.text;
    case Kind::Func: {
        std::string r = "[" + n.name + "]";
        if (n.kids.empty()) return r;
        r += "(";
        for (size_t i = 0; i < n.kids.size(); i++) { if (i) r += ","; r += inlSeq(n.kids[i]); }
        return r + ")";
    }
    case Kind::If: {
        std::string r = "[IF](" + inlSeq(n.kids[0]) + "){" + inlSeq(n.kids[1]) + "}";
        if (n.kids.size() > 2) r += "{" + inlSeq(n.kids[2]) + "}";
        return r + "[ENDIF]";
    }
    }
    return "";
}

inline bool containsIf(const Node& n) {
    if (n.kind == Kind::If) return true;
    for (auto& k : n.kids) if (containsIf(k)) return true;
    return false;
}

struct Formatter {
    int width = 100;
    std::string unit = "    ";

    std::string ind(int lvl) const { std::string r; for (int i = 0; i < lvl; i++) r += unit; return r; }
    bool fits(const std::string& s, int lvl) const {
        return !hasNewline(s) && (int)(s.size() + lvl * unit.size()) <= width;
    }

    std::string seq(const Node& s, int lvl) const {
        std::string r; for (auto& k : s.kids) r += node(k, lvl); return r;
    }

    std::string block(const Node& s, int lvl) const {
        std::string i = inlSeq(s);
        if (s.kids.empty()) return "{}";
        if (!containsIf(s) && fits(i, lvl + 1) && i.size() <= 40) return "{" + i + "}";
        return "{\n" + ind(lvl + 1) + seq(s, lvl + 1) + "\n" + ind(lvl) + "}";
    }

    std::string node(const Node& n, int lvl) const {
        std::string i = inl(n);
        if (n.kind == Kind::Text || n.kind == Kind::Tag) return i;
        if (n.kind == Kind::Seq) return seq(n, lvl);
        if (fits(i, lvl) && !(n.kind == Kind::If && containsIf(n.kids[1])) &&
            !(n.kind == Kind::If && n.kids.size() > 2 && containsIf(n.kids[2])))
            return i;
        if (n.kind == Kind::Func) {
            std::string r = "[" + n.name + "](\n";
            for (size_t k = 0; k < n.kids.size(); k++) {
                r += ind(lvl + 1) + seq(n.kids[k], lvl + 1);
                if (k + 1 < n.kids.size()) r += ",";
                r += "\n";
            }
            return r + ind(lvl) + ")";
        }
        // IF
        std::string c = inlSeq(n.kids[0]);
        std::string r = (fits("[IF](" + c + "){", lvl))
            ? "[IF](" + c + ")"
            : "[IF](\n" + ind(lvl + 1) + seq(n.kids[0], lvl + 1) + "\n" + ind(lvl) + ")";
        r += block(n.kids[1], lvl);
        if (n.kids.size() > 2) r += block(n.kids[2], lvl);
        return r + "[ENDIF]";
    }
};

inline std::string format(const std::string& src, int width = 100, const std::string& indentUnit = "    ") {
    Parser ps(src); Node root = ps.parse();
    Formatter f; f.width = width; f.unit = indentUnit;
    return f.seq(root, 0);
}

// Remove every whitespace run that contains a line break (outside <* *> tags).
inline std::string compact(const std::string& src) {
    std::string out; size_t i = 0; int tag = 0;
    while (i < src.size()) {
        if (src.compare(i, 2, "<*") == 0) { tag++; out += "<*"; i += 2; continue; }
        if (tag && src.compare(i, 2, "*>") == 0) { tag--; out += "*>"; i += 2; continue; }
        if (!tag && isspace((unsigned char)src[i])) {
            size_t j = i; while (j < src.size() && isspace((unsigned char)src[j])) j++;
            std::string run = src.substr(i, j - i);
            if (!hasNewline(run)) out += run;
            i = j; continue;
        }
        out += src[i++];
    }
    return out;
}

} // namespace cpq
