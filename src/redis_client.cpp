
#include "redis_client.hpp"
#include "logger.hpp"

#include <cstdlib>
#include <cstring>
#include <sstream>
#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <mutex>
#include <string>

#include <sys/time.h>

namespace {

// =========================================================
// OPENSSL INITIALIZATION
// =========================================================

std::once_flag sslInitFlag;

// =========================================================
// REDIS CONFIGURATION
// =========================================================

struct RedisConfig {

    std::string host;
    std::string username;
    std::string password;

    int port = 6379;

    bool tls = false;
};

// =========================================================
// URL DECODING
// =========================================================

std::string urlDecode(const std::string& input) {

    std::string output;

    for (size_t i = 0; i < input.size(); ++i) {

        if (input[i] == '%' && i + 2 < input.size()) {

            try {

                int value = std::stoi(
                    input.substr(i + 1, 2),
                    nullptr,
                    16
                );

                output += static_cast<char>(value);

                i += 2;

            } catch (...) {

                throw std::runtime_error(
                    "Invalid Redis URL encoding"
                );
            }

        } else {

            output += input[i];
        }
    }

    return output;
}

// =========================================================
// PARSE REDIS URL
// Supports redis:// and rediss://
// =========================================================

RedisConfig parseRedisUrl(const std::string& url) {

    RedisConfig config;

    size_t schemeEnd = url.find("://");

    if (schemeEnd == std::string::npos) {

        throw std::runtime_error(
            "Invalid Redis URL scheme"
        );
    }

    std::string scheme = url.substr(0, schemeEnd);

    if (scheme == "rediss") {

        config.tls = true;

    } else if (scheme == "redis") {

        config.tls = false;

    } else {

        throw std::runtime_error(
            "Unsupported Redis URL scheme"
        );
    }

    std::string rest = url.substr(schemeEnd + 3);

    // Remove database path and query parameters
    size_t pathPos = rest.find('/');
    size_t queryPos = rest.find('?');

    size_t endPos = std::string::npos;

    if (pathPos != std::string::npos) {
        endPos = pathPos;
    }

    if (
        queryPos != std::string::npos &&
        (
            endPos == std::string::npos ||
            queryPos < endPos
        )
    ) {
        endPos = queryPos;
    }

    std::string authority = rest.substr(0, endPos);

    // Extract username and password
    size_t atPos = authority.rfind('@');

    if (atPos != std::string::npos) {

        std::string auth = authority.substr(0, atPos);

        authority = authority.substr(atPos + 1);

        size_t colon = auth.find(':');

        if (colon != std::string::npos) {

            config.username = urlDecode(
                auth.substr(0, colon)
            );

            config.password = urlDecode(
                auth.substr(colon + 1)
            );

        } else {

            config.password = urlDecode(auth);
        }
    }

    // Extract host and port
    size_t colon = authority.rfind(':');

    if (colon != std::string::npos) {

        config.host = authority.substr(0, colon);

        std::string portString =
            authority.substr(colon + 1);

        if (portString.empty()) {

            throw std::runtime_error(
                "Redis port is empty"
            );
        }

        size_t consumed = 0;

        int port = std::stoi(
            portString,
            &consumed
        );

        if (
            consumed != portString.size() ||
            port < 1 ||
            port > 65535
        ) {

            throw std::runtime_error(
                "Invalid Redis port"
            );
        }

        config.port = port;

    } else {

        config.host = authority;
    }

    if (config.host.empty()) {

        throw std::runtime_error(
            "Redis hostname is empty"
        );
    }

    return config;
}

} // namespace


// =========================================================
// CONSTRUCTOR
// =========================================================

RedisClient::RedisClient(const std::string& url)
    : url_(url)
{
    connect();
}


// =========================================================
// DESTRUCTOR
// =========================================================

RedisClient::~RedisClient() {

    std::lock_guard<std::mutex> lock(mutex_);

    disconnect();
}


// =========================================================
// DISCONNECT
// =========================================================

void RedisClient::disconnect() {

    // Free Redis connection first.
    if (ctx_) {

        redisFree(ctx_);

        ctx_ = nullptr;
    }

    // Then free TLS context.
    if (ssl_ctx_) {

        redisFreeSSLContext(ssl_ctx_);

        ssl_ctx_ = nullptr;
    }
}


// =========================================================
// CONNECT
// =========================================================

void RedisClient::connect() {

    disconnect();

    RedisConfig config = parseRedisUrl(url_);

    // Initialize OpenSSL once.
    if (config.tls) {

        std::call_once(
            sslInitFlag,
            []() {

                if (redisInitOpenSSL() != REDIS_OK) {

                    throw std::runtime_error(
                        "Failed to initialize Redis OpenSSL"
                    );
                }
            }
        );
    }

    // Connection timeout
    timeval timeout{};

    timeout.tv_sec = 10;
    timeout.tv_usec = 0;

    ctx_ = redisConnectWithTimeout(
        config.host.c_str(),
        config.port,
        timeout
    );

    if (!ctx_ || ctx_->err) {

        std::string error = ctx_
            ? ctx_->errstr
            : "Redis allocation failed";

        disconnect();

        throw std::runtime_error(
            "Redis connection failed: " + error
        );
    }

    // =====================================================
    // TLS CONNECTION
    // =====================================================

    if (config.tls) {

        redisSSLContextError sslError;

        ssl_ctx_ = redisCreateSSLContext(
            nullptr,
            nullptr,
            nullptr,
            nullptr,
            config.host.c_str(),
            &sslError
        );

        if (!ssl_ctx_) {

            disconnect();

            throw std::runtime_error(
                "Redis TLS context creation failed"
            );
        }

        if (
            redisInitiateSSLWithContext(
                ctx_,
                ssl_ctx_
            ) != REDIS_OK
        ) {

            std::string error = ctx_->errstr;

            disconnect();

            throw std::runtime_error(
                "Redis TLS handshake failed: " + error
            );
        }

        Logger::info(
            "Redis TLS connection established"
        );
    }

    // =====================================================
    // REDIS AUTHENTICATION
    // =====================================================

    if (!config.password.empty()) {

        redisReply* authReply = nullptr;

        if (!config.username.empty()) {

            authReply = static_cast<redisReply*>(
                redisCommand(
                    ctx_,
                    "AUTH %b %b",
                    config.username.data(),
                    config.username.size(),
                    config.password.data(),
                    config.password.size()
                )
            );

        } else {

            authReply = static_cast<redisReply*>(
                redisCommand(
                    ctx_,
                    "AUTH %b",
                    config.password.data(),
                    config.password.size()
                )
            );
        }

        if (!authReply) {

            std::string error = ctx_->errstr;

            disconnect();

            throw std::runtime_error(
                "Redis AUTH failed: " + error
            );
        }

        bool authenticated =
            authReply->type == REDIS_REPLY_STATUS &&
            authReply->str &&
            std::string(authReply->str) == "OK";

        std::string authError =
            authReply->str
                ? authReply->str
                : "Unknown AUTH error";

        freeReplyObject(authReply);

        if (!authenticated) {

            disconnect();

            throw std::runtime_error(
                "Redis authentication rejected: " +
                authError
            );
        }

        Logger::info(
            "Redis authentication successful"
        );
    }

    Logger::info(
        "Redis connected successfully"
    );
}


// =========================================================
// RECONNECT
// =========================================================

void RedisClient::reconnect() {

    Logger::warn(
        "Redis reconnecting..."
    );

    disconnect();

    connect();

    Logger::info(
        "Redis reconnected successfully"
    );
}


// =========================================================
// CHECK REDIS RESPONSE
// =========================================================

void RedisClient::checkReply(
    redisReply* reply,
    const std::string& command
) {

    if (!reply) {

        std::string error =
            ctx_
                ? ctx_->errstr
                : "Redis context unavailable";

        try {

            reconnect();

        } catch (const std::exception& e) {

            Logger::error(
                "Redis reconnect failed: %s",
                e.what()
            );
        }

        throw std::runtime_error(
            command + " failed: " + error
        );
    }

    if (reply->type == REDIS_REPLY_ERROR) {

        std::string error =
            reply->str
                ? reply->str
                : "Unknown Redis error";

        freeReplyObject(reply);

        throw std::runtime_error(
            command + " Redis error: " + error
        );
    }
}


// =========================================================
// BLPOP
// =========================================================

std::string RedisClient::blpop(
    const std::string& key,
    int timeoutSeconds
) {

    if (timeoutSeconds < 0) {

        throw std::invalid_argument(
            "BLPOP timeout cannot be negative"
        );
    }

    std::lock_guard<std::mutex> lock(mutex_);

    if (!ctx_ || ctx_->err) {
        reconnect();
    }

    redisReply* reply = static_cast<redisReply*>(
        redisCommand(
            ctx_,
            "BLPOP %b %d",
            key.data(),
            key.size(),
            timeoutSeconds
        )
    );

    checkReply(reply, "BLPOP");

    // Redis timeout returns NIL.
    if (reply->type == REDIS_REPLY_NIL) {

        freeReplyObject(reply);

        return "";
    }

    if (
        reply->type != REDIS_REPLY_ARRAY ||
        reply->elements != 2 ||
        !reply->element[1]
    ) {

        freeReplyObject(reply);

        throw std::runtime_error(
            "BLPOP returned an invalid response"
        );
    }

    redisReply* value = reply->element[1];

    std::string result;

    if (value->str) {

        result.assign(
            value->str,
            value->len
        );
    }

    freeReplyObject(reply);

    return result;
}


// =========================================================
// LPUSH
// =========================================================

void RedisClient::lpush(
    const std::string& key,
    const std::string& value
) {

    std::lock_guard<std::mutex> lock(mutex_);

    if (!ctx_ || ctx_->err) {
        reconnect();
    }

    redisReply* reply = static_cast<redisReply*>(
        redisCommand(
            ctx_,
            "LPUSH %b %b",
            key.data(),
            key.size(),
            value.data(),
            value.size()
        )
    );

    checkReply(reply, "LPUSH");

    freeReplyObject(reply);
}


// =========================================================
// SETEX
// =========================================================

void RedisClient::setex(
    const std::string& key,
    int ttl,
    const std::string& value
) {

    if (ttl <= 0) {

        throw std::invalid_argument(
            "SETEX TTL must be positive"
        );
    }

    std::lock_guard<std::mutex> lock(mutex_);

    if (!ctx_ || ctx_->err) {
        reconnect();
    }

    redisReply* reply = static_cast<redisReply*>(
        redisCommand(
            ctx_,
            "SETEX %b %d %b",
            key.data(),
            key.size(),
            ttl,
            value.data(),
            value.size()
        )
    );

    checkReply(reply, "SETEX");

    freeReplyObject(reply);
}


// =========================================================
// GET
// =========================================================

std::string RedisClient::get(
    const std::string& key
) {

    std::lock_guard<std::mutex> lock(mutex_);

    // Reconnect if connection is unavailable.
    if (!ctx_ || ctx_->err) {
        reconnect();
    }

    // Execute Redis GET command.
    redisReply* reply = static_cast<redisReply*>(
        redisCommand(
            ctx_,
            "GET %b",
            key.data(),
            key.size()
        )
    );

    checkReply(reply, "GET");

    std::string result;

    // Redis returns NIL when key does not exist.
    if (reply->type == REDIS_REPLY_NIL) {

        freeReplyObject(reply);

        return "";
    }

    // Redis GET should return a string.
    if (
        reply->type == REDIS_REPLY_STRING &&
        reply->str
    ) {

        result.assign(
            reply->str,
            reply->len
        );

    } else {

        freeReplyObject(reply);

        throw std::runtime_error(
            "GET returned an invalid response"
        );
    }

    freeReplyObject(reply);

    return result;
}
