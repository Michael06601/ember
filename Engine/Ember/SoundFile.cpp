#include "SoundFile.h"
#include "Audio.h"
#include "Files.h"
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <algorithm>
#include <format>
#include <stdexcept>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")

using Microsoft::WRL::ComPtr;

namespace ember {
namespace {

constexpr DWORD FirstAudio = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);

struct MediaFoundation {
    HRESULT result = MFStartup(MF_VERSION, MFSTARTUP_LITE);
    ~MediaFoundation() {
        if (SUCCEEDED(result)) MFShutdown();
    }
};

std::vector<int16_t> toStereo(const std::vector<int16_t>& in, UINT32 channels, UINT32 rate) {
    const size_t frames = in.size() / channels;
    if (!frames) return {};
    const size_t count = static_cast<size_t>(uint64_t(frames) * Audio::SampleRate / rate);
    std::vector<int16_t> out(count * 2);
    for (size_t i = 0; i < count; ++i) {
        const double position = double(i) * rate / Audio::SampleRate;
        const size_t a = std::min(size_t(position), frames - 1), b = std::min(a + 1, frames - 1);
        for (UINT32 side = 0; side < 2; ++side) {
            const UINT32 c = std::min(side, channels - 1);
            const double from = in[a * channels + c], to = in[b * channels + c];
            out[i * 2 + side] = static_cast<int16_t>(from + (to - from) * (position - double(a)));
        }
    }
    return out;
}

}

std::vector<int16_t> loadSound(const std::filesystem::path& path) {
    const auto check = [&](HRESULT hr, const char* what) {
        if (FAILED(hr)) throw std::runtime_error(std::format("{}: {} (0x{:08X})", toUtf8(path), what, unsigned(hr)));
    };
    if (!std::filesystem::is_regular_file(path)) throw std::runtime_error("cannot open " + toUtf8(path));

    const MediaFoundation media;
    check(media.result, "Windows media support is not available");
    ComPtr<IMFSourceReader> reader;
    check(MFCreateSourceReaderFromURL(path.c_str(), nullptr, &reader), "not a supported sound file");
    check(reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE), "cannot select streams");
    check(reader->SetStreamSelection(FirstAudio, TRUE), "the file has no sound");

    ComPtr<IMFMediaType> wanted;
    check(MFCreateMediaType(&wanted), "out of memory");
    wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    wanted->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
    wanted->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    check(reader->SetCurrentMediaType(FirstAudio, nullptr, wanted.Get()), "cannot decode this format");

    ComPtr<IMFMediaType> actual;
    UINT32 channels = 0, rate = 0, bits = 0;
    check(reader->GetCurrentMediaType(FirstAudio, &actual), "cannot decode this format");
    actual->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels);
    actual->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
    actual->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bits);
    if (!channels || !rate || bits != 16) check(MF_E_INVALIDMEDIATYPE, "cannot decode this format");

    std::vector<int16_t> samples;
    while (true) {
        DWORD flags = 0;
        ComPtr<IMFSample> sample;
        check(reader->ReadSample(FirstAudio, 0, nullptr, &flags, nullptr, &sample), "the file is damaged");
        if (sample) {
            ComPtr<IMFMediaBuffer> buffer;
            check(sample->ConvertToContiguousBuffer(&buffer), "the file is damaged");
            BYTE* data = nullptr;
            DWORD bytes = 0;
            check(buffer->Lock(&data, nullptr, &bytes), "the file is damaged");
            const auto* begin = reinterpret_cast<const int16_t*>(data);
            samples.insert(samples.end(), begin, begin + bytes / sizeof(int16_t));
            buffer->Unlock();
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
    }
    return toStereo(samples, channels, rate);
}

}
