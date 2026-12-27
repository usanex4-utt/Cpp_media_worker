#include "http/feed_handler.hpp"
#include "http/http_response.hpp"
#include "redis/redis_client.hpp"
#include "core/logger.hpp"

#include <functional>
#include <sstream>

namespace {

struct Request {
    std::string method;
    std::string path;
    std::string query;
};

bool parseRequestLine(const std::string& raw, Request& request) {
    std::istringstream line(raw.substr(0, raw.find('\n')));
    std::string target;
    std::string version;

    if (!(line >> request.method >> target >> version)) return false;

    const size_t mark = target.find('?');
    request.path = target.substr(0, mark);

    if (mark != std::string::npos) request.query = target.substr(mark + 1);

    return true;
}

std::string cacheKey(const std::string& surface, const std::string& ident) {
    const bool isMoments =
        surface == "moments_storyrow" || surface == "moments_feed" ||
        surface == "moments_mine" || surface == "moments_archive";

    if (isMoments) {
        // Strip the "moments_" prefix.
        return "usanex:cache:moments:" + surface.substr(8) + ":" + ident;
    }

    return "usanex:feed:" + surface + ":" + ident;
}

void serveFromCache(
    int client,
    const std::string& redisUrl,
    const std::string& key
) {
    try {
        RedisClient redis(redisUrl);
        const std::string body = redis.get(key);

        if (body.empty()) {
            sendJson(client, 404,
                R"({"error":"cache_miss","fallback":"fastapi"})", true);
            return;
        }

        sendJson(client, 200, body, true);
    } catch (const std::exception& e) {
        Logger::error(
            "Redis cache lookup failed for %s: %s", key.c_str(), e.what());
        sendJson(client, 500,
            R"({"error":"internal","service":"redis"})", true);
    }
}

} // namespace

void handleFeedRequest(
    int client,
    const std::string& redisUrl,
    const std::string& raw
) {
    Request request;

    if (!parseRequestLine(raw, request)) {
        sendJson(client, 400, R"({"error":"bad request"})", true);
        return;
    }

    if (request.method == "OPTIONS") {
        sendPreflight(client);
        return;
    }

    // Path format: /feed/<surface>/<ident>
    const std::string rest = request.path.substr(6);
    const size_t slash = rest.find('/');

    if (slash == std::string::npos) {
        sendJson(client, 400, R"({"error":"missing ident"})", true);
        return;
    }

    const std::string surface = rest.substr(0, slash);
    std::string ident = rest.substr(slash + 1);

    if (surface.empty() || ident.empty()) {
        sendJson(client, 400, R"({"error":"invalid surface or ident"})", true);
        return;
    }

    if (surface == "search" && !request.query.empty()) {
        ident = std::to_string(std::hash<std::string>{}(request.query));
    }

    const std::string key = cacheKey(surface, ident);
    Logger::info("Feed cache lookup: %s", key.c_str());
    serveFromCache(client, redisUrl, key);
}
