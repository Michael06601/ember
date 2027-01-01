#include "Audio.h"
#include "Log.h"
#include "Math.h"
#include <windows.h>
#include <wrl/client.h>
#include <xaudio2.h>
#pragma comment(lib, "xaudio2.lib")

namespace ember {

struct Audio::Impl {
    Microsoft::WRL::ComPtr<IXAudio2> device;
    IXAudio2MasteringVoice* master = nullptr;
    std::vector<IXAudio2SourceVoice*> voices;
    IXAudio2SourceVoice* music = nullptr;
    std::vector<std::vector<int16_t>> sounds;

    void submit(IXAudio2SourceVoice* voice, SoundId id, UINT32 loops) {
        XAUDIO2_BUFFER buffer{};
        buffer.Flags = XAUDIO2_END_OF_STREAM;
        buffer.AudioBytes = static_cast<UINT32>(sounds[id].size() * sizeof(int16_t));
        buffer.pAudioData = reinterpret_cast<const BYTE*>(sounds[id].data());
        buffer.LoopCount = loops;
        voice->SubmitSourceBuffer(&buffer);
        voice->Start();
    }
};

Audio::Audio() : m(std::make_unique<Impl>()) {
    if (FAILED(XAudio2Create(&m->device)) || FAILED(m->device->CreateMasteringVoice(&m->master))) {
        log("Audio: no output device, sound is off");
        m->master = nullptr;
        return;
    }
    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 2;
    format.nSamplesPerSec = SampleRate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = 4;
    format.nAvgBytesPerSec = SampleRate * 4;
    if (FAILED(m->device->CreateSourceVoice(&m->music, &format))) m->music = nullptr;
    for (int i = 0; i < 24; ++i) {
        IXAudio2SourceVoice* voice = nullptr;
        if (SUCCEEDED(m->device->CreateSourceVoice(&voice, &format, 0, 4.0f))) m->voices.push_back(voice);
    }
}

Audio::~Audio() {
    for (auto* voice : m->voices) voice->DestroyVoice();
    if (m->music) m->music->DestroyVoice();
    if (m->master) m->master->DestroyVoice();
}

SoundId Audio::create(const std::vector<float>& samples) {
    std::vector<int16_t> stereo(samples.size() * 2);
    for (size_t i = 0; i < samples.size(); ++i)
        stereo[i * 2] = stereo[i * 2 + 1] = static_cast<int16_t>(std::clamp(samples[i], -1.0f, 1.0f) * 32767);
    return createStereo(std::move(stereo));
}

SoundId Audio::createStereo(std::vector<int16_t> samples) {
    m->sounds.push_back(std::move(samples));
    return static_cast<SoundId>(m->sounds.size() - 1);
}

SoundId Audio::melody(std::initializer_list<Tone> notes) {
    std::vector<float> all;
    for (const Tone& note : notes) {
        const auto samples = synthesize(note);
        all.insert(all.end(), samples.begin(), samples.end());
    }
    return create(std::move(all));
}

std::vector<float> Audio::synthesize(const Tone& tone) {
    std::vector<float> out(static_cast<size_t>(tone.seconds * SampleRate));
    float phase = 0;
    uint32_t noise = 0x12345678;
    for (size_t i = 0; i < out.size(); ++i) {
        const float t = float(i) / out.size();
        phase += lerp(tone.from, tone.to, t) / SampleRate;
        phase -= std::floor(phase);
        float s = 0;
        switch (tone.wave) {
        case Wave::Sine: s = std::sin(phase * 2 * Pi); break;
        case Wave::Square: s = phase < 0.5f ? 0.6f : -0.6f; break;
        case Wave::Triangle: s = 4 * std::abs(phase - 0.5f) - 1; break;
        case Wave::Noise:
            noise ^= noise << 13, noise ^= noise >> 17, noise ^= noise << 5;
            s = float(noise) / float(UINT32_MAX) * 2 - 1;
            break;
        }
        // Short fade in, long fade out: without them every sound would start and end with a click.
        const float attack = std::min(1.0f, i / (0.004f * SampleRate));
        out[i] = s * tone.volume * attack * (1 - t) * (1 - t);
    }
    return out;
}

void Audio::play(SoundId id, float volume, float pitch) {
    if (id >= m->sounds.size() || m->sounds[id].empty()) return;
    for (auto* voice : m->voices) {
        XAUDIO2_VOICE_STATE state;
        voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
        if (state.BuffersQueued) continue;
        voice->SetVolume(volume);
        voice->SetFrequencyRatio(std::clamp(pitch, 0.1f, 4.0f));
        m->submit(voice, id, 0);
        return;
    }
}

void Audio::playMusic(SoundId id, float volume) {
    stopMusic();
    if (!m->music || id >= m->sounds.size() || m->sounds[id].empty()) return;
    m->music->SetVolume(volume);
    m->submit(m->music, id, XAUDIO2_LOOP_INFINITE);
}

void Audio::stopMusic() {
    if (!m->music) return;
    m->music->Stop();
    m->music->FlushSourceBuffers();
}

void Audio::setMuted(bool muted) {
    m_muted = muted;
    if (m->master) m->master->SetVolume(muted ? 0.0f : 1.0f);
}

}
