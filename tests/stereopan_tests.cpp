// Tests for reading, panning and writing WAV files (see stereopan.h)

#include "exceptions.h"
#include "stereopan.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>

using marengo::amaze::AmazeRuntimeException;
using marengo::amaze::panned;
using marengo::amaze::readWav;
using marengo::amaze::WavAudio;
using marengo::amaze::writeWav;

namespace {

class TempFile {
public:
    TempFile()
        : m_path(std::filesystem::temp_directory_path() / "amaze_stereopan_test.wav")
    {
    }
    ~TempFile()
    {
        std::filesystem::remove(m_path);
    }
    std::string path() const
    {
        return m_path.string();
    }

private:
    std::filesystem::path m_path;
};

// Stereo, with one frame: left 1000, right -2000
WavAudio stereoFrame()
{
    return { 2, 48000, { 1000, -2000 } };
}

} // namespace

TEST_CASE("A WAV file is read back as it was written")
{
    TempFile file;
    const WavAudio audio { 2, 48000, { 0, 1, -1, 32767, -32768, 1234 } };
    writeWav(file.path(), audio);
    const WavAudio read = readWav(file.path());
    CHECK(read.channels == 2);
    CHECK(read.sampleRate == 48000);
    CHECK(read.samples == audio.samples);
    CHECK(std::filesystem::file_size(file.path()) == 44 + 12);
}

TEST_CASE("Reading a WAV file skips chunks other than its format and data")
{
    TempFile file;
    writeWav(file.path(), { 1, 22050, { 5, -5 } });
    // Insert a "LIST" chunk of odd size (so padded) after the format chunk
    std::ifstream in(file.path(), std::ios::binary);
    std::string data { std::istreambuf_iterator<char>(in), {} };
    in.close();
    data.insert(36, std::string("LIST\x03\0\0\0abc\0", 12));
    std::ofstream(file.path(), std::ios::binary) << data;
    const WavAudio read = readWav(file.path());
    CHECK(read.channels == 1);
    CHECK(read.sampleRate == 22050);
    CHECK(read.samples == std::vector<int16_t> { 5, -5 });
}

TEST_CASE("Reading something which isn't a WAV file fails")
{
    TempFile file;
    std::ofstream(file.path()) << "not a WAV file at all";
    CHECK_THROWS_AS(readWav(file.path()), AmazeRuntimeException);
    CHECK_THROWS_AS(readWav(file.path() + ".missing"), AmazeRuntimeException);
}

TEST_CASE("Panned to the middle, a sound is unchanged")
{
    const WavAudio result = panned(stereoFrame(), 0.0);
    CHECK(result.channels == 2);
    CHECK(result.sampleRate == 48000);
    CHECK(result.samples == std::vector<int16_t> { 1000, -2000 });
}

TEST_CASE("Panned fully to one side, a sound is mono, on that side only")
{
    // (Half of each channel: (1000 - 2000) / 2)
    CHECK(panned(stereoFrame(), -1.0).samples == std::vector<int16_t> { -500, 0 });
    CHECK(panned(stereoFrame(), 1.0).samples == std::vector<int16_t> { 0, -500 });
    // Beyond the sides is the same as the sides
    CHECK(panned(stereoFrame(), -3.0).samples == std::vector<int16_t> { -500, 0 });
}

TEST_CASE("Panned part way, a sound is narrowed, and quieter on the further side")
{
    // A quarter of the other channel mixed in, then the left at half volume
    const WavAudio result = panned(stereoFrame(), 0.5);
    CHECK(result.samples == std::vector<int16_t> { (750 - 500) / 2, -1500 + 250 });
}

TEST_CASE("Panning a mono sound makes it stereo")
{
    const WavAudio mono { 1, 44100, { 100, 200 } };
    CHECK(panned(mono, 0.0).samples == std::vector<int16_t> { 100, 100, 200, 200 });
    CHECK(panned(mono, -0.5).samples == std::vector<int16_t> { 100, 50, 200, 100 });
}
