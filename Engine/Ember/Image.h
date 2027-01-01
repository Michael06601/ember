#pragma once
#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace ember {

struct Image {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
};

// PNG, JPEG, BMP, GIF and TIFF. Both throw std::runtime_error.
Image loadImage(const std::filesystem::path& path);
Image decodeImage(std::span<const uint8_t> bytes);

}
