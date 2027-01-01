#pragma once
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <vector>

namespace ember {

using SoundId = uint32_t;
enum class Wave { Sine, Square, Triangle, Noise };

struct Tone {
    float from = 440, to = 440;
    float seconds = 0.2f;
    Wave wave = Wave::Sine;
    float volume = 0.5f;
};

class Audio {
public:
    static constexpr int SampleRate = 44100;

    Audio();
    ~Audio();

    SoundId create(const std::vector<float>& samples);  // mono, -1..1
    SoundId createStereo(std::vector<int16_t> samples);
    SoundId tone(const Tone& tone) { return create(synthesize(tone)); }
    SoundId melody(std::initializer_list<Tone> notes);
    void play(SoundId sound, float volume = 1, float pitch = 1);
    void playMusic(SoundId sound, float volume = 1);
    void stopMusic();

    void setMuted(bool muted);
    bool muted() const { return m_muted; }

private:
    static std::vector<float> synthesize(const Tone& tone);
    struct Impl;
    std::unique_ptr<Impl> m;
    bool m_muted = false;
};

}
