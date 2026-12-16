// Tiny JSON DOM (parse + pretty dump) used for the app config file.
#pragma once
#include <string>
#include <utility>
#include <vector>

class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolVal = false;
    double numVal = 0;
    std::string strVal;
    std::vector<Json> arrVal;
    std::vector<std::pair<std::string, Json>> objVal;

    static Json object() { Json j; j.type = Type::Object; return j; }
    static Json array() { Json j; j.type = Type::Array; return j; }
    static Json str(const std::string& s) { Json j; j.type = Type::String; j.strVal = s; return j; }
    static Json num(double n) { Json j; j.type = Type::Number; j.numVal = n; return j; }
    static Json boolean(bool b) { Json j; j.type = Type::Bool; j.boolVal = b; return j; }

    const Json* find(const std::string& key) const;
    Json& set(const std::string& key, Json v);

    bool getBool(const std::string& key, bool def) const;
    int getInt(const std::string& key, int def) const;
    std::string getStr(const std::string& key, const std::string& def) const;
    std::vector<std::string> getStringArray(const std::string& key) const;

    static bool parse(const std::string& text, Json& out, std::string* err = nullptr);
    std::string dump(int indent = 2) const;

private:
    void dumpTo(std::string& out, int indent, int depth) const;
};
