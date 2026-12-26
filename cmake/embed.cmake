# Turns a recipe file into a C++ source: cmake -DIN=... -DOUT=... [-DNAME=function -DHEADER=file] -P embed.cmake
if(NOT NAME)
  set(NAME builtInRecipes)
  set(HEADER recipes.h)
endif()
file(READ "${IN}" hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
file(WRITE "${OUT}" "#include \"${HEADER}\"\nstatic const unsigned char kText[] = {${bytes}};\nstd::string ${NAME}() { return std::string(reinterpret_cast<const char*>(kText), sizeof kText); }\n")
