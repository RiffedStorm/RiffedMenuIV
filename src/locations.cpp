#include "locations.h"
#include "config.h"
#include "log.h"
#include <windows.h>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace {

std::vector<Locations::Location> g_list;
bool g_loaded = false;

std::string Path() { return Config::Dir() + "locations.ini"; }

void Load()
{
    g_loaded = true;
    std::ifstream f(Path());
    for (std::string line; std::getline(f, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        std::stringstream ss(line);
        Locations::Location l{};
        std::string field;
        if (!std::getline(ss, l.name, '|') || l.name.empty()) continue;
        float* v[] = { &l.x, &l.y, &l.z, &l.heading };
        bool ok = true;
        for (float* p : v) ok = ok && std::getline(ss, field, '|') && sscanf(field.c_str(), "%f", p) == 1;
        if (ok) g_list.push_back(l);
    }
}

void Store()
{
    std::ofstream f(Path(), std::ios::trunc);
    if (!f) { Log("Locations: cannot write %s", Path().c_str()); return; }
    f << "# RiffedMenu IV saved locations: name|x|y|z|heading\n";
    char buf[96];
    for (const auto& l : g_list) {
        snprintf(buf, sizeof(buf), "|%.2f|%.2f|%.2f|%.1f\n", l.x, l.y, l.z, l.heading);
        f << l.name << buf;
    }
}

} // namespace

namespace Locations {

const std::vector<Location>& All() { if (!g_loaded) Load(); return g_list; }

void Add(const std::string& name, float x, float y, float z, float heading)
{
    All();
    std::string n;
    for (char c : name) if (c != '|' && (unsigned char)c >= 32) n += c;   // '|' separates the fields
    if (n.empty()) return;
    for (auto& l : g_list) if (l.name == n) { l = { n, x, y, z, heading }; Store(); return; }
    g_list.push_back({ n, x, y, z, heading });
    Store();
}

void Remove(int i)
{
    if (i < 0 || i >= (int)All().size()) return;
    g_list.erase(g_list.begin() + i);
    Store();
}

void Clear()
{
    ::DeleteFileA(Path().c_str());
    g_list.clear();
    g_loaded = true;
}

}
