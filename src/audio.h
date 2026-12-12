#pragma once

// Sound effects and background music. A QApplication must exist before this
// is constructed.

#include <QAudioOutput>
#include <QMediaPlayer>
#include <QTemporaryDir>

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

class QSoundEffect;

namespace marengo {
namespace amaze {

class Audio {
public:
    Audio();
    ~Audio();

    // Load a sound & supply a key to reference it
    void soundLoad(const std::string& key, const std::string& filename);
    // Play once at the given volume (0 to 1), unless already playing, in
    // which case it carries on at that volume
    void soundPlay(const std::string& key, float volume = 1.f);
    // Play once at the given volume (0 to 1) from the beginning, stopping it
    // first if it's already playing
    void soundRestart(const std::string& key, float volume = 1.f);
    // Load a sound which can be played to the left or right (see
    // soundPlayPanned()). It must be a 16-bit PCM WAV file.
    void soundLoadPanned(const std::string& key, const std::string& filename);
    // Play a sound loaded with soundLoadPanned() once, at the given volume
    // (0 to 1) and position, from the left (pan -1) to the right (pan 1).
    // Only one plays at a time: if it's already playing louder, this is
    // ignored; otherwise that's stopped, and this starts from the beginning.
    void soundPlayPanned(const std::string& key, float volume, double pan);
    // Loop at the given volume (percent), starting it if not already playing
    void soundLoop(const std::string& key, float volume);
    // Loop at the given volume (percent) from the beginning, stopping it
    // first if it's already playing (or fading)
    void soundLoopRestart(const std::string& key, float volume);
    // Reduce the volume a little; call repeatedly to fade out
    void soundFade(const std::string& key);

    void musicLoad(const std::string& filename);
    void musicPlayLoop();
    void setMusicVolumePercent(int percent);
    // Fade the music out a step, pausing it once it's silent; call each tick
    // to fade out quickly (e.g. while the game is paused)
    void musicFadeOut();
    // Fade the music back in a step, resuming it where it was paused; call
    // each tick to fade in quickly
    void musicFadeIn();

private:
    QSoundEffect& sound(const std::string& key);

    std::unordered_map<std::string, std::unique_ptr<QSoundEffect>> m_sounds;
    // For each sound loaded with soundLoadPanned(), its copies from the
    // furthest left to the furthest right, which are kept in m_pannedDir
    std::unordered_map<std::string, std::vector<std::unique_ptr<QSoundEffect>>> m_pannedSounds;
    QTemporaryDir m_pannedDir;
    QAudioOutput m_musicOutput;
    QMediaPlayer m_music;
    // The volume the user chose (0 to 1), and how far it's faded in, from 0
    // (silent) to 1 (at that volume)
    float m_musicVolume { 1.f };
    float m_musicFadeLevel { 1.f };
    void applyMusicVolume();
};

} // namespace amaze
} // namespace marengo
