#pragma once
#include "Files.h"
#include <format>
#include <string>

namespace ember {

void logMessage(const std::string& message);
[[noreturn]] void fatalMessage(const std::string& message);

template <class... Args>
void log(std::format_string<Args...> format, Args&&... args) {
    logMessage(std::format(format, std::forward<Args>(args)...));
}

template <class... Args>
[[noreturn]] void fatal(std::format_string<Args...> format, Args&&... args) {
    fatalMessage(std::format(format, std::forward<Args>(args)...));
}

}
