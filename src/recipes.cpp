#include "recipes.h"
#include <cstdlib>
#include <locale>
#include <sstream>

static double number(const std::string& s) {
    std::istringstream i(s); i.imbue(std::locale::classic());
    double v; char rest;
    if (!(i >> v) || i >> rest) throw Error("not a number: " + s);
    return v;
}

std::vector<Recipe> parseRecipes(const std::string& text) {
    std::vector<Recipe> out;
    std::istringstream in(text);
    int line = 0;
    for (std::string l; std::getline(in, l);) {
        line++;
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (l.empty() || l[0] == '#') continue;
        std::vector<std::string> c;
        std::istringstream s(l);
        for (std::string t; std::getline(s, t, '\t');) c.push_back(t);
        try {
            if (c.size() != 20) throw Error("needs 20 columns");
            Recipe r;
            char* end;
            r.hash = std::strtoull(c[0].c_str(), &end, 16);
            if (c[0].size() != 16 || *end) throw Error("bad hash");
            r.format = int(number(c[1])); r.w = int(number(c[2])); r.h = int(number(c[3]));
            r.dsFile = c[4]; r.dsTexture = c[5]; r.pcAsset = c[6]; r.pcW = int(number(c[7])); r.pcH = int(number(c[8]));
            if (c[9] == "item") r.mode = Recipe::Item;
            else if (c[9] == "face") r.mode = Recipe::Face;
            else if (c[9] == "mask") r.mode = Recipe::Mask;
            else throw Error("unknown mode " + c[9]);
            for (size_t i = 0; i < 6; i++) r.m[i] = number(c[10 + i]);
            r.outline = int(number(c[16])); r.shadow = number(c[17]) != 0; r.blur = number(c[18]); r.marks = number(c[19]);
            if (r.outline < 0 || r.outline > 16 || r.blur < .3 || r.blur > 16) throw Error("a value is out of range");
            out.push_back(r);
        } catch (const Error& e) { throw Error("Recipe file, line " + std::to_string(line) + ": " + e.what()); }
    }
    return out;
}
