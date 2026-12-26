// The sound in a 3DS film (MobiClip .moflex, IMA ADPCM), read and replaced in place.
#pragma once
#include "image.h"

class Film {
public:
    explicit Film(Bytes file);
    std::vector<int16_t> sound() const;                     // interleaved stereo, 48 kHz
    void setSound(const std::vector<int16_t>& s);           // same length; nothing else in the file changes
    const Bytes& file() const { return d_; }
    size_t soundBytes() const;                              // how much of the file is sound
private:
    struct Piece { size_t at, n; };
    using Packet = std::vector<Piece>;
    Bytes gather(const Packet& p) const;
    Bytes d_;
    std::vector<Packet> packets_;
};
