#include "json.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

void appendUtf8(std::string& out, unsigned cp) {
    if (cp <= 0x7F) {
        out += (char)cp;
    } else if (cp <= 0x7FF) {
        out += (char)(0xC0 | (cp >> 6));
        out += (char)(0x80 | (cp & 0x3F));
    } else if (cp <= 0xFFFF) {
        out += (char)(0xE0 | (cp >> 12));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    } else {
        out += (char)(0xF0 | (cp >> 18));
        out += (char)(0x80 | ((cp >> 12) & 0x3F));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    }
}

int hexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

struct Parser {
    const std::string& s;
    size_t i = 0;
    std::string err;

    explicit Parser(const std::string& text) : s(text) {}

    void skipWs() {
        while (i < s.size()) {
            char c = s[i];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') { i++; continue; }
            // tolerate // comments (handy for hand-edited config)
            if (c == '/' && i + 1 < s.size() && s[i + 1] == '/') {
                while (i < s.size() && s[i] != '\n') i++;
                continue;
            }
            break;
        }
    }

    bool fail(const char* m) {
        if (err.empty()) err = std::string(m) + "（位置 " + std::to_string(i) + "）";
        return false;
    }

    bool parseValue(Json& out, int depth) {
        if (depth > 64) return fail("嵌套过深");
        skipWs();
        if (i >= s.size()) return fail("内容意外结束");
        char c = s[i];
        if (c == '{') return parseObject(out, depth);
        if (c == '[') return parseArray(out, depth);
        if (c == '"') {
            out.type = Json::Type::String;
            return parseString(out.strVal);
        }
        if (c == 't') {
            if (s.compare(i, 4, "true") == 0) { i += 4; out.type = Json::Type::Bool; out.boolVal = true; return true; }
            return fail("无效字面量");
        }
        if (c == 'f') {
            if (s.compare(i, 5, "false") == 0) { i += 5; out.type = Json::Type::Bool; out.boolVal = false; return true; }
            return fail("无效字面量");
        }
        if (c == 'n') {
            if (s.compare(i, 4, "null") == 0) { i += 4; out.type = Json::Type::Null; return true; }
            return fail("无效字面量");
        }
        if (c == '-' || (c >= '0' && c <= '9')) return parseNumber(out);
        return fail("无法识别的字符");
    }

    bool parseNumber(Json& out) {
        size_t start = i;
        if (s[i] == '-') i++;
        while (i < s.size() && ((s[i] >= '0' && s[i] <= '9') || s[i] == '.' || s[i] == 'e' || s[i] == 'E' ||
                                s[i] == '+' || s[i] == '-')) {
            if ((s[i] == '+' || s[i] == '-') && s[i - 1] != 'e' && s[i - 1] != 'E') break;
            i++;
        }
        std::string tok = s.substr(start, i - start);
        char* endp = nullptr;
        double v = strtod(tok.c_str(), &endp);
        if (!endp || *endp != '\0') return fail("数字格式无效");
        out.type = Json::Type::Number;
        out.numVal = v;
        return true;
    }

    bool parseString(std::string& out) {
        // assumes s[i] == '"'
        i++;
        out.clear();
        while (i < s.size()) {
            char c = s[i++];
            if (c == '"') return true;
            if (c == '\\') {
                if (i >= s.size()) return fail("转义不完整");
                char e = s[i++];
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
                        if (i + 4 > s.size()) return fail("\\u 转义不完整");
                        unsigned cp = 0;
                        for (int k = 0; k < 4; k++) {
                            int h = hexVal(s[i + k]);
                            if (h < 0) return fail("\\u 转义无效");
                            cp = (cp << 4) | (unsigned)h;
                        }
                        i += 4;
                        if (cp >= 0xD800 && cp <= 0xDBFF && i + 6 <= s.size() && s[i] == '\\' && s[i + 1] == 'u') {
                            unsigned lo = 0;
                            bool ok = true;
                            for (int k = 0; k < 4; k++) {
                                int h = hexVal(s[i + 2 + k]);
                                if (h < 0) { ok = false; break; }
                                lo = (lo << 4) | (unsigned)h;
                            }
                            if (ok && lo >= 0xDC00 && lo <= 0xDFFF) {
                                i += 6;
                                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                            }
                        }
                        appendUtf8(out, cp);
                        break;
                    }
                    default: return fail("未知转义");
                }
            } else {
                out += c;
            }
        }
        return fail("字符串未闭合");
    }

    bool parseArray(Json& out, int depth) {
        i++; // [
        out.type = Json::Type::Array;
        out.arrVal.clear();
        skipWs();
        if (i < s.size() && s[i] == ']') { i++; return true; }
        for (;;) {
            Json v;
            if (!parseValue(v, depth + 1)) return false;
            out.arrVal.push_back(std::move(v));
            skipWs();
            if (i >= s.size()) return fail("数组未闭合");
            if (s[i] == ',') { i++; continue; }
            if (s[i] == ']') { i++; return true; }
            return fail("数组分隔符无效");
        }
    }

    bool parseObject(Json& out, int depth) {
        i++; // {
        out.type = Json::Type::Object;
        out.objVal.clear();
        skipWs();
        if (i < s.size() && s[i] == '}') { i++; return true; }
        for (;;) {
            skipWs();
            if (i >= s.size() || s[i] != '"') return fail("对象的键必须是字符串");
            std::string key;
            if (!parseString(key)) return false;
            skipWs();
            if (i >= s.size() || s[i] != ':') return fail("缺少冒号");
            i++;
            Json v;
            if (!parseValue(v, depth + 1)) return false;
            out.objVal.emplace_back(std::move(key), std::move(v));
            skipWs();
            if (i >= s.size()) return fail("对象未闭合");
            if (s[i] == ',') { i++; continue; }
            if (s[i] == '}') { i++; return true; }
            return fail("对象分隔符无效");
        }
    }
};

void dumpString(std::string& out, const std::string& s) {
    out += '"';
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
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += (char)c;
                }
        }
    }
    out += '"';
}

} // namespace

const Json* Json::find(const std::string& key) const {
    if (type != Type::Object) return nullptr;
    for (const auto& kv : objVal) {
        if (kv.first == key) return &kv.second;
    }
    return nullptr;
}

Json& Json::set(const std::string& key, Json v) {
    if (type != Type::Object) { type = Type::Object; objVal.clear(); }
    for (auto& kv : objVal) {
        if (kv.first == key) { kv.second = std::move(v); return kv.second; }
    }
    objVal.emplace_back(key, std::move(v));
    return objVal.back().second;
}

bool Json::getBool(const std::string& key, bool def) const {
    const Json* m = find(key);
    if (!m) return def;
    if (m->type == Type::Bool) return m->boolVal;
    if (m->type == Type::Number) return m->numVal != 0;
    return def;
}

int Json::getInt(const std::string& key, int def) const {
    const Json* m = find(key);
    if (!m) return def;
    if (m->type == Type::Number) return (int)std::lround(m->numVal);
    if (m->type == Type::String) {
        char* endp = nullptr;
        long v = strtol(m->strVal.c_str(), &endp, 10);
        if (endp && endp != m->strVal.c_str()) return (int)v;
    }
    return def;
}

std::string Json::getStr(const std::string& key, const std::string& def) const {
    const Json* m = find(key);
    if (!m) return def;
    if (m->type == Type::String) return m->strVal;
    return def;
}

std::vector<std::string> Json::getStringArray(const std::string& key) const {
    std::vector<std::string> out;
    const Json* m = find(key);
    if (!m || m->type != Type::Array) return out;
    for (const auto& v : m->arrVal) {
        if (v.type == Type::String) out.push_back(v.strVal);
    }
    return out;
}

bool Json::parse(const std::string& text, Json& out, std::string* err) {
    Parser p(text);
    out = Json();
    if (!p.parseValue(out, 0)) {
        if (err) *err = p.err;
        return false;
    }
    p.skipWs();
    if (p.i != text.size()) {
        if (err) *err = "JSON 末尾有多余内容";
        return false;
    }
    return true;
}

std::string Json::dump(int indent) const {
    std::string out;
    dumpTo(out, indent, 0);
    return out;
}

void Json::dumpTo(std::string& out, int indent, int depth) const {
    switch (type) {
        case Type::Null: out += "null"; break;
        case Type::Bool: out += boolVal ? "true" : "false"; break;
        case Type::Number: {
            if (std::floor(numVal) == numVal && std::fabs(numVal) < 1e15) {
                out += std::to_string((long long)numVal);
            } else {
                char buf[64];
                snprintf(buf, sizeof(buf), "%.6g", numVal);
                out += buf;
            }
            break;
        }
        case Type::String: dumpString(out, strVal); break;
        case Type::Array: {
            if (arrVal.empty()) { out += "[]"; break; }
            out += '[';
            for (size_t k = 0; k < arrVal.size(); k++) {
                if (k) out += ',';
                if (indent > 0) { out += '\n'; out.append((depth + 1) * indent, ' '); }
                arrVal[k].dumpTo(out, indent, depth + 1);
            }
            if (indent > 0) { out += '\n'; out.append(depth * indent, ' '); }
            out += ']';
            break;
        }
        case Type::Object: {
            if (objVal.empty()) { out += "{}"; break; }
            out += '{';
            for (size_t k = 0; k < objVal.size(); k++) {
                if (k) out += ',';
                if (indent > 0) { out += '\n'; out.append((depth + 1) * indent, ' '); }
                dumpString(out, objVal[k].first);
                out += indent > 0 ? ": " : ":";
                objVal[k].second.dumpTo(out, indent, depth + 1);
            }
            if (indent > 0) { out += '\n'; out.append(depth * indent, ' '); }
            out += '}';
            break;
        }
    }
}
