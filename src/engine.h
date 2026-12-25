// Puts a PC drawing on its 3DS picture. tools/engine.py is the same thing in Python.
#pragma once
#include "image.h"

const int kScale = 4;               // finished size : 3DS size

struct Recipe {
    uint64_t hash = 0;              // CityHash64 of the 3DS picture
    int format = 0, w = 0, h = 0;   // of the 3DS picture as stored
    std::string dsFile, dsTexture, pcAsset;
    int pcW = 0, pcH = 0;
    enum Mode { Item, Face, Mask } mode = Item;
    double m[6] = {};               // PC pixels -> 3DS pixels, 2x3
    int outline = 0;                // black outline, finished pixels
    bool shadow = false;            // the soft shadow of the 3DS item pictures
    double blur = 2.2;              // reach of the colour map, 3DS pixels
    double marks = 0;               // from this share of the height down, dark marks come from the 3DS picture; 0: off
};

Image8 makePicture(const Recipe& r, const Image8& pc, const Image8& ds);   // ds upright; result upright, 4x
