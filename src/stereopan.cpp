#include "stereopan.h"
#include "exceptions.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <iterator>

namespace marengo {
namespace amaze {

namespace {

// WAV files are little-endian, whatever the machine is

uint32_t readU32(const std::vector<char>& data, size_t offset)
{
    uint32_t value = 0;
    for (int i = 3; i >= 0; --i) {
        value = (value << 8) | static_cast<uint8_t>(data[offset + i]);
    }
    return value;
}

uint16_t readU16(const std::vector<char>& data, size_t offset)
{
    return static_cast<uint16_t>(
        static_cast<uint8_t>(data[offset]) | (static_cast<uint8_t>(data[offset + 1]) << 8));
}

void appendU32(std::vector<char>& data, uint32_t value)
{
    for (int i = 0; i < 4; ++i) {
        data.push_back(static_cast<char>((value >> (8 * i)) & 0xFF));
    }
}

void appendU16(std::vector<char>& data, uint16_t value)
{
    data.push_back(static_cast<char>(value & 0xFF));
    data.push_back(static_cast<char>(value >> 8));
}

void appendTag(std::vector<char>& data, const char (&tag)[5])
{
    data.insert(data.end(), tag, tag + 4);
}

bool hasTag(const std::vector<char>& data, size_t offset, const char (&tag)[5])
{
    return std::equal(tag, tag + 4, data.begin() + static_cast<std::ptrdiff_t>(offset));
}

constexpr uint16_t WAVE_FORMAT_PCM = 1;
constexpr uint16_t WAVE_FORMAT_EXTENSIBLE = 0xFFFE;

} // namespace

WavAudio readWav(const std::string& filename)
{
    std::ifstream file(filename, std::ios::binary);
    if (!file) {
        throw AmazeRuntimeException(std::format("Can't read sound ({})", filename));
    }
    const std::vector<char> data { std::istreambuf_iterator<char>(file), {} };
    auto fail = [&](const std::string& reason) {
        return AmazeRuntimeException(std::format("Unsupported WAV file ({}): {}", filename, reason));
    };
    if (data.size() < 12 || !hasTag(data, 0, "RIFF") || !hasTag(data, 8, "WAVE")) {
        throw fail("not a WAV file");
    }

    WavAudio audio;
    bool haveFormat = false;
    size_t offset = 12;
    while (offset + 8 <= data.size()) {
        const uint32_t size = readU32(data, offset + 4);
        const size_t body = offset + 8;
        if (body + size > data.size()) {
            throw fail("truncated");
        }
        if (hasTag(data, offset, "fmt ")) {
            if (size < 16) {
                throw fail("bad format chunk");
            }
            const uint16_t format = readU16(data, body);
            const uint16_t bits = readU16(data, body + 14);
            audio.channels = readU16(data, body + 2);
            audio.sampleRate = static_cast<int>(readU32(data, body + 4));
            if ((format != WAVE_FORMAT_PCM && format != WAVE_FORMAT_EXTENSIBLE) || bits != 16) {
                throw fail("not 16-bit PCM");
            }
            if (audio.channels != 1 && audio.channels != 2) {
                throw fail("not mono or stereo");
            }
            haveFormat = true;
        } else if (hasTag(data, offset, "data")) {
            if (!haveFormat) {
                throw fail("no format before the data");
            }
            audio.samples.resize(size / 2);
            for (size_t i = 0; i < audio.samples.size(); ++i) {
                audio.samples[i] = static_cast<int16_t>(readU16(data, body + 2 * i));
            }
            return audio;
        }
        // (Chunks are padded to an even size)
        offset = body + size + (size & 1);
    }
    throw fail("no data");
}

void writeWav(const std::string& filename, const WavAudio& audio)
{
    const auto dataSize = static_cast<uint32_t>(audio.samples.size() * 2);
    const auto blockAlign = static_cast<uint16_t>(audio.channels * 2);
    std::vector<char> data;
    data.reserve(44 + dataSize);
    appendTag(data, "RIFF");
    appendU32(data, 36 + dataSize);
    appendTag(data, "WAVE");
    appendTag(data, "fmt ");
    appendU32(data, 16);
    appendU16(data, WAVE_FORMAT_PCM);
    appendU16(data, static_cast<uint16_t>(audio.channels));
    appendU32(data, static_cast<uint32_t>(audio.sampleRate));
    appendU32(data, static_cast<uint32_t>(audio.sampleRate) * blockAlign);
    appendU16(data, blockAlign);
    appendU16(data, 16);
    appendTag(data, "data");
    appendU32(data, dataSize);
    for (int16_t sample : audio.samples) {
        appendU16(data, static_cast<uint16_t>(sample));
    }

    std::ofstream file(filename, std::ios::binary);
    file.write(data.data(), static_cast<std::streamsize>(data.size()));
    if (!file) {
        throw AmazeRuntimeException(std::format("Can't write sound ({})", filename));
    }
}

WavAudio panned(const WavAudio& audio, double pan)
{
    pan = std::clamp(pan, -1.0, 1.0);
    const double amount = std::abs(pan);
    // Each side is mixed with this much of the other, narrowing the stereo
    // image, down to mono (half of each) at either side
    const double blend = amount / 2.0;
    // And the further side is made quieter
    const double leftGain = pan > 0.0 ? 1.0 - amount : 1.0;
    const double rightGain = pan < 0.0 ? 1.0 - amount : 1.0;

    WavAudio result;
    result.channels = 2;
    result.sampleRate = audio.sampleRate;
    const size_t frames = audio.samples.size() / audio.channels;
    result.samples.resize(frames * 2);
    for (size_t i = 0; i < frames; ++i) {
        const double left = audio.samples[i * audio.channels];
        const double right = audio.samples[i * audio.channels + audio.channels - 1];
        const double newLeft = (left * (1.0 - blend) + right * blend) * leftGain;
        const double newRight = (right * (1.0 - blend) + left * blend) * rightGain;
        result.samples[i * 2] = static_cast<int16_t>(std::lround(newLeft));
        result.samples[i * 2 + 1] = static_cast<int16_t>(std::lround(newRight));
    }
    return result;
}

} // namespace amaze
} // namespace marengo
