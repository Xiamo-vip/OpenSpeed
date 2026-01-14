#include "logger.h"
#include <iostream>

Logger& Logger::inst() {
    static Logger i;
    return i;
}

void Logger::log(const std::string& message) {
    inst().logImpl(message);
}

void Logger::logImpl(const std::string& message) {
    if (isDebug) {
        std::cout << "[LOG]: " << message << std::endl;
    }
}
