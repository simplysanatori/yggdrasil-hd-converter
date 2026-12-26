// The PC game's voice clips, and mixing them into a film's own sound.
#pragma once
#include "image.h"
#include <map>

constexpr int kRate = 48000;            // the 3DS films' sound: 48 kHz stereo

struct Sound { int channels = 0, rate = 0; std::vector<float> s; size_t frames() const { return channels ? s.size() / size_t(channels) : 0; } };
struct Line { double at = 0, volume = 1; std::string bank; int clip = 0; size_t samples = 0; };
struct FilmPlan { std::string id, file; uint64_t size = 0; uint32_t crc = 0; double level = 0; std::map<std::string, std::vector<Line>> lines; };

std::string builtInLines();
std::vector<FilmPlan> parseLines(const std::string& text);
Sound decodeClip(const Bytes& bankFile, int clip);          // bankFile: the PC game's .uexp
Sound toStereo48k(const Sound& in);

struct MixReport { int lines = 0, cut = 0; double voice = 0, film = 0, lowest = 1; };
// film: interleaved stereo. clips: one for each line. level: bring the voices to this many dB, 0 leaves them as they are.
MixReport mixVoices(std::vector<int16_t>& film, const std::vector<Line>& lines, const std::vector<const Sound*>& clips, double level);
