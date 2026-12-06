
#pragma once

#include <chrono>
#include <cstdio>
#include <ctime>
#include <mutex>

class Logger {
public:
    template <typename... Args>
    static void info(const char* fmt, Args... args) {
        log("INFO", fmt, args...);
    }

    template <typename... Args>
    static void warn(const char* fmt, Args... args) {
        log("WARN", fmt, args...);
    }

    template <typename... Args>
    static void error(const char* fmt, Args... args) {
        log("ERROR", fmt, args...);
    }

private:
    template <typename... Args>
    static void log(const char* level, const char* fmt, Args... args) {
        static std::mutex mutex;
        std::lock_guard<std::mutex> lock(mutex);

        const auto now = std::chrono::system_clock::now();
        const std::time_t timeValue =
            std::chrono::system_clock::to_time_t(now);

        std::tm timeInfo{};

        #ifdef _WIN32
            localtime_s(&timeInfo, &timeValue);
        #else
            localtime_r(&timeValue, &timeInfo);
        #endif

        char timeBuffer[32]{};

        std::strftime(
            timeBuffer,
            sizeof(timeBuffer),
            "%Y-%m-%d %H:%M:%S",
            &timeInfo
        );

        std::printf("[%s] [%s] ", timeBuffer, level);

        if constexpr (sizeof...(Args) > 0) {
            std::printf(fmt, args...);
        } else {
            std::printf("%s", fmt);
        }

        std::printf("\n");
        std::fflush(stdout);
    }
};
