#include "worker/media_worker.hpp"
#include "jobs/job_processor.hpp"
#include "redis/redis_client.hpp"
#include "core/logger.hpp"

#include <nlohmann/json.hpp>

#include <chrono>
#include <thread>

using nlohmann::json;

namespace {

std::string runJob(const std::string& jobJson) {
    try {
        return processJob(jobJson);
    } catch (const std::exception& e) {
        return json{{"success", false}, {"error", e.what()}}
            .dump(-1, ' ', false, json::error_handler_t::replace);
    }
}

void consumeJobs(RedisClient& redis) {
    while (true) {
        std::string jobJson;

        try {
            jobJson = redis.blpop(kJobQueue, 5);
        } catch (const std::exception& e) {
            Logger::error("BLPOP failed: %s", e.what());
            std::this_thread::sleep_for(std::chrono::seconds(2));
            continue;
        }

        if (jobJson.empty()) continue;

        Logger::info("Processing job: %.200s", jobJson.c_str());
        const std::string result = runJob(jobJson);

        try {
            redis.lpush(kResultQueue, result);
        } catch (const std::exception& e) {
            Logger::error("LPUSH result failed: %s", e.what());
        }

        Logger::info("Result: %.200s", result.c_str());
    }
}

} // namespace

void runMediaWorker(const std::string& redisUrl) {
    while (true) {
        try {
            Logger::info("Connecting to Redis Cloud...");
            RedisClient redis(redisUrl);
            Logger::info("Redis Cloud connected. Worker started.");
            consumeJobs(redis);
        } catch (const std::exception& e) {
            Logger::error("Redis Cloud worker error: %s", e.what());
            Logger::warn("Retrying Redis Cloud connection in 5 seconds...");
            std::this_thread::sleep_for(std::chrono::seconds(5));
        }
    }
}
