// Tiny INI reader/writer (UTF-8, ';' and '#' comments). Keeps section and key order.
#pragma once
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace imcore {

struct IniSection {
    std::string name;
    std::vector<std::pair<std::string, std::string>> items;
    const std::string* Find(const std::string& k) const {
        for (auto& i : items) if (i.first == k) return &i.second;
        return nullptr;
    }
    void Set(const std::string& k, const std::string& v) {
        for (auto& i : items) if (i.first == k) { i.second = v; return; }
        items.emplace_back(k, v);
    }
    int GetInt(const std::string& k, int d) const {
        auto* v = Find(k); if (!v || v->empty()) return d;
        try { return std::stoi(*v); } catch (...) { return d; }
    }
    float GetFloat(const std::string& k, float d) const {
        auto* v = Find(k); if (!v || v->empty()) return d;
        try { return std::stof(*v); } catch (...) { return d; }
    }
    bool GetBool(const std::string& k, bool d) const { return GetInt(k, d ? 1 : 0) != 0; }
    void SetInt(const std::string& k, long long v) { Set(k, std::to_string(v)); }
    void SetFloat(const std::string& k, float v) {
        std::ostringstream o; o << v; Set(k, o.str());
    }
};

struct Ini {
    std::vector<IniSection> sections;
    IniSection* Find(const std::string& n) {
        for (auto& s : sections) if (s.name == n) return &s;
        return nullptr;
    }
    IniSection& Get(const std::string& n) {
        if (auto* s = Find(n)) return *s;
        sections.push_back({n, {}});
        return sections.back();
    }
    static std::string Trim(const std::string& s) {
        size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    }
    bool Load(const std::string& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        std::string line;
        IniSection* cur = nullptr;
        bool first = true;
        while (std::getline(f, line)) {
            if (first && line.size() >= 3 && (unsigned char)line[0] == 0xEF && (unsigned char)line[1] == 0xBB && (unsigned char)line[2] == 0xBF) line.erase(0, 3);
            first = false;
            std::string t = Trim(line);
            if (t.empty() || t[0] == ';' || t[0] == '#') continue;
            if (t.front() == '[' && t.back() == ']') { cur = &Get(t.substr(1, t.size() - 2)); continue; }
            size_t eq = t.find('=');
            if (eq == std::string::npos || !cur) continue;
            cur->Set(Trim(t.substr(0, eq)), Trim(t.substr(eq + 1)));
        }
        return true;
    }
    bool Save(const std::string& path) const {
        std::string tmp = path + ".tmp";
        {
            std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
            if (!f) return false;
            for (auto& s : sections) {
                f << '[' << s.name << "]\r\n";
                for (auto& i : s.items) f << i.first << '=' << i.second << "\r\n";
                f << "\r\n";
            }
            if (!f) return false;
        }
        std::remove(path.c_str());
        return std::rename(tmp.c_str(), path.c_str()) == 0;
    }
};

}  // namespace imcore
