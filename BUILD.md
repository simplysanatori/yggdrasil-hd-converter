# Building Yggdrasil HD Converter

Needs CMake 3.16 or newer and a C++17 compiler. Everything else is in `third_party`.

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build -j4
    ctest --test-dir build

Windows x64 from Linux, with mingw-w64 installed:

    cmake -S . -B build-win -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake -DCMAKE_BUILD_TYPE=Release
    cmake --build build-win -j4

# Running

    yggdrasil-hd-converter --3ds "<game>.3ds" --out "<empty folder>"

`--help` lists the rest. Exit code 0: everything was made, 2: some pictures were skipped, 1: nothing was made.

    yggdrasil-dub --3ds "<game>.3ds" --out "<empty folder>" --voices en

# Recipes

`recipes/recipes.tsv` is built into the program. One line per picture: names, sizes, the 3DS picture's hash and a few numbers. `tools/export_recipes.py` makes it and needs Python with numpy, scipy, opencv and Pillow. `tools/engine.py` is the Python version of `src/engine.cpp`; change both together.

`recipes/lines.tsv` is the same for `yggdrasil-dub`: which voice clip goes where in which film, and no sound. `tools/export_lines.py` makes it.

Before sharing, `tools/check_no_art.py build/yggdrasil-hd-converter build/yggdrasil-dub` checks that the repo and the programs hold no pictures or sound.
