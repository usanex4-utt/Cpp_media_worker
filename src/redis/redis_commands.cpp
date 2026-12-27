// Redis commands used by the worker and the feed API.
#include "redis/redis_client.hpp"
#include "core/logger.hpp"

#include <stdexcept>

void RedisClient::checkReply(const Reply& reply, const std::string& command) {
    if (!reply) {
        const std::string error =
            ctx_ ? ctx_->errstr : "Redis context unavailable";

        try {
            reconnect();
        } catch (const std::exception& e) {
            Logger::error("Redis reconnect failed: %s", e.what());
        }

        throw std::runtime_error(command + " failed: " + error);
    }

    if (reply->type == REDIS_REPLY_ERROR) {
        const std::string error =
            reply->str ? reply->str : "Unknown Redis error";
        throw std::runtime_error(command + " Redis error: " + error);
    }
}

std::string RedisClient::blpop(const std::string& key, int timeoutSeconds) {
    if (timeoutSeconds < 0) {
        throw std::invalid_argument("BLPOP timeout cannot be negative");
    }

    std::lock_guard<std::mutex> lock(mutex_);
    ensureConnected();

    const Reply reply(static_cast<redisReply*>(redisCommand(
        ctx_, "BLPOP %b %d", key.data(), key.size(), timeoutSeconds)));
    checkReply(reply, "BLPOP");

    if (reply->type == REDIS_REPLY_NIL) return "";

    if (reply->type != REDIS_REPLY_ARRAY || reply->elements != 2 ||
        !reply->element[1]) {
        throw std::runtime_error("BLPOP returned an invalid response");
    }

    const redisReply* value = reply->element[1];
    return value->str ? std::string(value->str, value->len) : std::string();
}

void RedisClient::lpush(const std::string& key, const std::string& value) {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureConnected();

    const Reply reply(static_cast<redisReply*>(redisCommand(
        ctx_, "LPUSH %b %b",
        key.data(), key.size(), value.data(), value.size())));
    checkReply(reply, "LPUSH");
}

std::string RedisClient::get(const std::string& key) {
    std::lock_guard<std::mutex> lock(mutex_);
    ensureConnected();

    const Reply reply(static_cast<redisReply*>(
        redisCommand(ctx_, "GET %b", key.data(), key.size())));
    checkReply(reply, "GET");

    if (reply->type == REDIS_REPLY_NIL) return "";

    if (reply->type != REDIS_REPLY_STRING || !reply->str) {
        throw std::runtime_error("GET returned an invalid response");
    }

    return std::string(reply->str, reply->len);
}
