#include "core/logger.hpp"
#include "http/http_server.hpp"
#include "worker/media_worker.hpp"

#include <cstdlib>
#include <string>
#include <thread>

namespace {

constexpr int kDefaultPort = 10000;

std::string readEnv(const char* name) {
    const char* value = std::getenv(name);
    return value ? value : "";
}

// Returns -1 when PORT is set but invalid.
int readPort() {
    const std::string text = readEnv("PORT");
    if (text.empty()) return kDefaultPort;

    char* end = nullptr;
    const long port = std::strtol(text.c_str(), &end, 10);

    if (end == text.c_str() || *end != '\0' || port < 1 || port > 65535) {
        Logger::error("Invalid PORT environment variable: %s", text.c_str());
        return -1;
    }

    return static_cast<int>(port);
}

} // namespace

int main() {
    const std::string redisUrl = readEnv("REDIS_CLOUD_URL");

    if (redisUrl.empty()) {
        Logger::error("REDIS_CLOUD_URL environment variable is not set");
        return 1;
    }

    const int port = readPort();
    if (port < 0) return 1;

    Logger::info("USANEX Media Worker starting...");
    Logger::info("Redis queue: %s", kJobQueue);
    Logger::info("Redis results: %s", kResultQueue);
    Logger::info("HTTP port: %d", port);

    // Jobs run in the background; the main thread serves HTTP.
    std::thread(runMediaWorker, redisUrl).detach();

    if (!runHttpServer(port, redisUrl)) {
        Logger::error("HTTP server failed to start");
        return 1;
    }

    return 0;
}
