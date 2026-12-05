#include "redis_client.hpp"
#include "logger.hpp"

#include <cstring>

// Minimal URL parsing:
//   redis://[user:pass@]host:port
//   rediss://[user:pass@]host:port
static redisContext* connectUrl(const std::string& url, bool& tls) {
    tls = url.rfind("rediss://", 0) == 0;

    std::string rest = url.substr(url.find("://") + 3);
    std::string hostPart = rest;
    size_t at = rest.find('@');
    if (at != std::string::npos) hostPart = rest.substr(at + 1);

    std::string host = hostPart;
    int port = 6379;
    size_t colon = hostPart.find(':');
    if (colon != std::string::npos) {
        host = hostPart.substr(0, colon);
        port = std::stoi(hostPart.substr(colon + 1));
    }

    struct timeval tv{5, 0};
    redisContext* c = redisConnectWithTimeout(host.c_str(), port, tv);
    if (!c || c->err) {
        std::string err = c ? c->errstr : "alloc failed";
        if (c) redisFree(c);
        throw std::runtime_error("redis connect failed: " + err);
    }

    if (tls) {
        Logger::warn("TLS requested; ensure hiredis_ssl is linked for rediss://");
    }
    return c;
}

RedisClient::RedisClient(const std::string& url) {
    bool tls = false;
    ctx_ = connectUrl(url, tls);
}

RedisClient::~RedisClient() {
    if (ctx_) redisFree(ctx_);
}

std::string RedisClient::blpop(const std::string& key, int timeoutSeconds) {
    redisReply* r = (redisReply*)redisCommand(
        ctx_, "BLPOP %s %d", key.c_str(), timeoutSeconds);
    if (!r) throw std::runtime_error("BLPOP null reply");
    std::string out;
    if (r->type == REDIS_REPLY_ARRAY && r->elements == 2) {
        out = r->element[1]->str ? r->element[1]->str : "";
    }
    freeReplyObject(r);
    return out;
}

void RedisClient::lpush(const std::string& key, const std::string& value) {
    redisReply* r = (redisReply*)redisCommand(
        ctx_, "LPUSH %s %s", key.c_str(), value.c_str());
    if (!r) throw std::runtime_error("LPUSH null reply");
    freeReplyObject(r);
}

void RedisClient::setex(const std::string& key, int ttl, const std::string& value) {
    redisReply* r = (redisReply*)redisCommand(
        ctx_, "SETEX %s %d %s", key.c_str(), ttl, value.c_str());
    if (!r) throw std::runtime_error("SETEX null reply");
    freeReplyObject(r);
}