#pragma once

// Reading, panning and writing WAV files, so that a sound can be heard to the
// left or right (see Audio::soundLoadPanned()). Only 16-bit PCM WAV files,
// mono or stereo, are supported.

#include <cstdint>
#include <string>
#include <vector>

namespace marengo {
namespace amaze {

struct WavAudio {
    int channels { 1 }; // 1 or 2
    int sampleRate { 44100 };
    std::vector<int16_t> samples; // interleaved, if stereo
};

// Throws AmazeRuntimeException if the file can't be read, or isn't a 16-bit
// PCM WAV file with one or two channels
WavAudio readWav(const std::string& filename);
// Throws AmazeRuntimeException if the file can't be written
void writeWav(const std::string& filename, const WavAudio& audio);

// The audio in stereo, moved to the left (pan -1) or right (pan 1), or left
// in the middle (pan 0). As it's moved over, its stereo image is narrowed,
// down to mono at either side, and the further side gets quieter, down to
// silent at either side. The nearer side stays at the original volume.
WavAudio panned(const WavAudio& audio, double pan);

} // namespace amaze
} // namespace marengo
