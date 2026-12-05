#include "redis_client.hpp"
#include "job_processor.hpp"
#include "logger.hpp"

#include <chrono>
#include <cstdlib>
#include <string>
#include <thread>

int main() {
    const char* url = std::getenv("REDIS_URL");
    if (!url) {
        Logger::error("REDIS_URL not set");
        return 1;
    }

    const std::string queue   = "usanex:jobs:media";
    const std::string results = "usanex:jobs:media:results";

    Logger::info("media_worker starting, queue=%s", queue.c_str());

    try {
        RedisClient redis(url);
        JobProcessor proc(redis);

        while (true) {
            std::string jobJson;
            try {
                jobJson = redis.blpop(queue, 5);
            } catch (std::exception& e) {
                Logger::error("BLPOP failed: %s", e.what());
                std::this_thread::sleep_for(std::chrono::seconds(2));
                continue;
            }

            if (jobJson.empty()) continue; // timeout

            Logger::info("processing job: %.200s", jobJson.c_str());

            std::string resultJson;
            try {
                resultJson = proc.process(jobJson);
            } catch (std::exception& e) {
                resultJson = std::string(R"({"success":false,"error":")")
                             + e.what() + "\"}";
            }

            try {
                redis.lpush(results, resultJson);
            } catch (std::exception& e) {
                Logger::error("LPUSH result failed: %s", e.what());
            }

            Logger::info("result: %.200s", resultJson.c_str());
        }
    } catch (std::exception& e) {
        Logger::error("fatal: %s", e.what());
        return 1;
    }
    return 0;
}