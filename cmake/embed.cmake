# Turns the recipe file into a C++ source: cmake -DIN=... -DOUT=... -P embed.cmake
file(READ "${IN}" hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
file(WRITE "${OUT}" "#include \"recipes.h\"\nstatic const unsigned char kText[] = {${bytes}};\nstd::string builtInRecipes() { return std::string(reinterpret_cast<const char*>(kText), sizeof kText); }\n")
