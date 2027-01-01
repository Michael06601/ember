#include "Log.h"
#include <windows.h>
#include <fstream>
#include <stdexcept>

namespace ember {

void logMessage(const std::string& message) {
    static std::ofstream file(exeFolder() / "ember.log", std::ios::trunc);
    const std::string line = message + "\n";
    OutputDebugStringA(line.c_str());
    file << line << std::flush;
}

void fatalMessage(const std::string& message) {
    logMessage("FATAL: " + message);
    throw std::runtime_error(message);
}

}
