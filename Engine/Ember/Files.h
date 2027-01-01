#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace ember {

std::filesystem::path exeFolder();

std::string toUtf8(const std::filesystem::path& path);
std::filesystem::path fromUtf8(std::string_view text);

std::vector<uint8_t> readFile(const std::filesystem::path& path);

}
