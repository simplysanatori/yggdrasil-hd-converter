# Building Yggdrasil HD Converter

Needs CMake 3.16 or newer and a C++17 compiler. Everything else is in `third_party`.

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build -j4
    ctest --test-dir build

Windows x64 from Linux, with mingw-w64 installed:

    cmake -S . -B build-win -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake -DCMAKE_BUILD_TYPE=Release
    cmake --build build-win -j4

# The web page

The page is the same C++ code built with [Emscripten](https://emscripten.org/docs/getting_started/downloads.html). I use version 7.0.5. With it installed and active:

    emcmake cmake -S . -B build-web -DCMAKE_BUILD_TYPE=Release
    cmake --build build-web -j4

That makes `build-web/yggdrasil.html`. Everything is in that one file, so you can open it straight from the folder. It doesn't need a server.

The page itself is in `web`: `page.html`, `page.js` and `worker.js`. `web.cpp` connects it to the C++ code, and `patch.cpp` makes the xdelta patch.

# Running

    yggdrasil-hd-converter --3ds "<game>.3ds" --out "<empty folder>"

`--help` lists the rest. Exit code 0: everything was made, 2: some pictures were skipped, 1: nothing was made.

    yggdrasil-dub --3ds "<game>.3ds" --out "<empty folder>" --voices en

# Recipes

`recipes/recipes.tsv` is built into the Converter. One line per picture: names, sizes, the 3DS picture's hash and a few numbers for where the PC drawing goes.

`recipes/lines.tsv` is built into Yggdrasil Dub. It says which voice clip goes where in which film.

# Before sharing

    build/check_repo . build/yggdrasil-hd-converter build/yggdrasil-dub

It checks that the source and the programs hold no pictures or sound from the games.
