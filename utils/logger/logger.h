#pragma once
#include <string>

class Logger {
public:
    static void log(const std::string& message);

private:
    Logger() = default;
    ~Logger() = default;

    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;

    static Logger& inst();

    void logImpl(const std::string& message);

private:
    bool isDebug = true;
};