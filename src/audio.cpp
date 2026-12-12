#include "audio.h"
#include "exceptions.h"
#include "log.h"
#include "stereopan.h"

#include <QFileInfo>
#include <QSoundEffect>

#include <algorithm>
#include <cmath>
#include <format>

namespace marengo {
namespace amaze {

namespace {

// Panned sounds (see Audio::soundLoadPanned()) have copies at this many
// positions, evenly spread from the furthest left to the furthest right
constexpr int PAN_POSITIONS = 9;
// The furthest left or right they're panned (see panned()): short of 1, so
// the further ear can still hear them a little
constexpr double MAX_PAN = 0.8;
// How much the music fades by each call to Audio::musicFadeOut() or
// musicFadeIn(): called each tick (120 a second), it takes about 0.4 seconds
constexpr float MUSIC_FADE_STEP = 1.f / 48.f;

void checkFileExists(const std::string& filename)
{
    if (!QFileInfo::exists(QString::fromStdString(filename))) {
        throw AmazeRuntimeException(std::format("File not found ({})", filename));
    }
}

} // namespace

Audio::Audio()
{
    m_music.setAudioOutput(&m_musicOutput);
    QObject::connect(
        &m_music,
        &QMediaPlayer::errorOccurred,
        &m_music,
        [](QMediaPlayer::Error, const QString& message) {
            mgo::Log::error(std::format("Music playback error: {}", message.toStdString()));
        });
}

Audio::~Audio() = default;

QSoundEffect& Audio::sound(const std::string& key)
{
    auto it = m_sounds.find(key);
    if (it == m_sounds.end()) {
        throw AmazeRuntimeException(std::format("Sound not loaded ({})", key));
    }
    return *it->second;
}

void Audio::soundLoad(const std::string& key, const std::string& filename)
{
    checkFileExists(filename);
    auto effect = std::make_unique<QSoundEffect>();
    effect->setSource(QUrl::fromLocalFile(QString::fromStdString(filename)));
    m_sounds[key] = std::move(effect);
}

void Audio::soundPlay(const std::string& key, float volume)
{
    auto& s = sound(key);
    s.setVolume(std::clamp(volume, 0.f, 1.f));
    if (!s.isPlaying()) {
        s.setLoopCount(1);
        s.play();
    }
}

void Audio::soundRestart(const std::string& key, float volume)
{
    auto& s = sound(key);
    s.stop();
    s.setVolume(std::clamp(volume, 0.f, 1.f));
    s.setLoopCount(1);
    s.play();
}

void Audio::soundLoadPanned(const std::string& key, const std::string& filename)
{
    checkFileExists(filename);
    if (!m_pannedDir.isValid()) {
        throw AmazeRuntimeException(std::format(
            "Can't make a temporary directory for sounds ({})",
            m_pannedDir.errorString().toStdString()));
    }
    const WavAudio audio = readWav(filename);
    auto& effects = m_pannedSounds[key];
    effects.clear();
    for (int i = 0; i < PAN_POSITIONS; ++i) {
        const double pan = MAX_PAN * (2.0 * i / (PAN_POSITIONS - 1) - 1.0);
        const QString path = m_pannedDir.filePath(QString::fromStdString(std::format("{}_{}.wav", key, i)));
        writeWav(path.toStdString(), panned(audio, pan));
        auto effect = std::make_unique<QSoundEffect>();
        effect->setSource(QUrl::fromLocalFile(path));
        effects.push_back(std::move(effect));
    }
}

void Audio::soundPlayPanned(const std::string& key, float volume, double pan)
{
    auto it = m_pannedSounds.find(key);
    if (it == m_pannedSounds.end()) {
        throw AmazeRuntimeException(std::format("Panned sound not loaded ({})", key));
    }
    auto& effects = it->second;
    volume = std::clamp(volume, 0.f, 1.f);
    // The loudest (i.e. nearest) wins: a quieter one doesn't interrupt it,
    // and it interrupts any quieter one
    for (const auto& effect : effects) {
        if (effect->isPlaying() && effect->volume() > volume) {
            return;
        }
    }
    for (const auto& effect : effects) {
        effect->stop();
    }
    const auto position = std::lround((std::clamp(pan, -1.0, 1.0) + 1.0) / 2.0 * (PAN_POSITIONS - 1));
    auto& s = *effects[static_cast<size_t>(position)];
    s.setVolume(volume);
    s.setLoopCount(1);
    s.play();
}

void Audio::soundLoop(const std::string& key, float volume)
{
    auto& s = sound(key);
    s.setVolume(std::clamp(volume, 0.f, 100.f) / 100.f);
    if (!s.isPlaying()) {
        s.setLoopCount(QSoundEffect::Infinite);
        s.play();
    }
}

void Audio::soundLoopRestart(const std::string& key, float volume)
{
    auto& s = sound(key);
    s.stop();
    s.setVolume(std::clamp(volume, 0.f, 100.f) / 100.f);
    s.setLoopCount(QSoundEffect::Infinite);
    s.play();
}

void Audio::soundFade(const std::string& key)
{
    auto& s = sound(key);
    s.setVolume(std::max(s.volume() - 0.03f, 0.f));
}

void Audio::musicLoad(const std::string& filename)
{
    checkFileExists(filename);
    m_music.setSource(QUrl::fromLocalFile(QString::fromStdString(filename)));
}

void Audio::musicPlayLoop()
{
    m_music.setLoops(QMediaPlayer::Infinite);
    m_musicFadeLevel = 1.f;
    applyMusicVolume();
    m_music.play();
}

void Audio::setMusicVolumePercent(int percent)
{
    m_musicVolume = static_cast<float>(std::clamp(percent, 0, 100)) / 100.f;
    applyMusicVolume();
}

void Audio::musicFadeOut()
{
    if (m_musicFadeLevel <= 0.f) {
        return;
    }
    m_musicFadeLevel = std::max(m_musicFadeLevel - MUSIC_FADE_STEP, 0.f);
    applyMusicVolume();
    if (m_musicFadeLevel <= 0.f) {
        m_music.pause();
    }
}

void Audio::musicFadeIn()
{
    if (m_musicFadeLevel >= 1.f) {
        return;
    }
    if (m_music.playbackState() == QMediaPlayer::PausedState) {
        m_music.play();
    }
    m_musicFadeLevel = std::min(m_musicFadeLevel + MUSIC_FADE_STEP, 1.f);
    applyMusicVolume();
}

void Audio::applyMusicVolume()
{
    m_musicOutput.setVolume(m_musicVolume * m_musicFadeLevel);
}

} // namespace amaze
} // namespace marengo
