// Writes an xdelta (VCDIFF, RFC 3284) patch piece by piece, for a file whose size stays the same.
#pragma once
#include "image.h"

Bytes patchHeader();
Bytes patchSame(uint64_t from, uint64_t to);                                    // this stretch stays as it is
Bytes patchChanged(uint64_t at, const Bytes& before, const Bytes& after);       // this one is replaced, same size
