#pragma once
#include <cstdint>
#include <filesystem>
#include <vector>

namespace ember {

// WAV, MP3, AAC/M4A, WMA and FLAC. Returns 16-bit stereo at Audio::SampleRate; throws std::runtime_error.
std::vector<int16_t> loadSound(const std::filesystem::path& path);

}
