
#include "feed_server.hpp"
#include "redis_client.hpp"
#include "logger.hpp"

#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <string>
#include <sstream>
#include <functional>

namespace {

struct Req {
    std::string method;
    std::string path;
    std::string query;
    bool valid = false;
};

Req parseReq(const char* raw, int len) {
    Req r;

    if (!raw || len <= 0) return r;

    std::istringstream ss(std::string(raw, len));
    std::string line;

    if (!std::getline(ss, line)) return r;

    if (!line.empty() && line.back() == '\r')
        line.pop_back();

    std::istringstream ls(line);
    std::string version;
    std::string target;

    if (!(ls >> r.method >> target >> version))
        return r;

    auto q = target.find('?');

    if (q == std::string::npos) {
        r.path = target;
    } else {
        r.path = target.substr(0, q);
        r.query = target.substr(q + 1);
    }

    r.valid = true;
    return r;
}

bool sendAll(int fd, const std::string& data) {
    size_t sent = 0;

    while (sent < data.size()) {
        ssize_t n = ::send(
            fd,
            data.data() + sent,
            data.size() - sent,
            0
        );

        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }

        if (n == 0) return false;

        sent += static_cast<size_t>(n);
    }

    return true;
}

void sendJson(int fd, int status, const std::string& body) {
    std::string reason;

    switch (status) {
        case 200: reason = "OK"; break;
        case 400: reason = "Bad Request"; break;
        case 404: reason = "Not Found"; break;
        case 500: reason = "Internal Server Error"; break;
        default: reason = "Error"; break;
    }

    std::string hdr =
        "HTTP/1.1 " + std::to_string(status) + " " + reason + "\r\n"
        "Content-Type: application/json; charset=utf-8\r\n"
        "Content-Length: " + std::to_string(body.size()) + "\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Access-Control-Allow-Methods: GET, OPTIONS\r\n"
        "Access-Control-Allow-Headers: Content-Type, Authorization\r\n"
        "Connection: close\r\n\r\n";

    sendAll(fd, hdr);
    sendAll(fd, body);
}

bool serveRedisCache(
    int fd,
    const std::string& redisUrl,
    const std::string& key
) {
    try {
        RedisClient redis(redisUrl);
        std::string body = redis.get(key);

        if (body.empty()) {
            sendJson(
                fd,
                404,
                R"({"error":"cache_miss","fallback":"fastapi"})"
            );
            return false;
        }

        sendJson(fd, 200, body);
        return true;

    } catch (const std::exception& e) {
        Logger::error(
            "Redis cache lookup failed for %s: %s",
            key.c_str(),
            e.what()
        );

        sendJson(
            fd,
            500,
            R"({"error":"internal","service":"redis"})"
        );

        return false;
    }
}

bool isMomentsSurface(const std::string& surface) {
    return
        surface == "moments_storyrow" ||
        surface == "moments_feed" ||
        surface == "moments_mine" ||
        surface == "moments_archive";
}

} // namespace

bool handleFeedRequest(
    int client,
    const std::string& redisUrl,
    const char* request,
    int requestLength
) {
    Req req = parseReq(request, requestLength);

    if (!req.valid) {
        sendJson(client, 400, R"({"error":"bad request"})");
        return true;
    }

    if (req.method == "OPTIONS") {
        std::string response =
            "HTTP/1.1 204 No Content\r\n"
            "Access-Control-Allow-Origin: *\r\n"
            "Access-Control-Allow-Methods: GET, OPTIONS\r\n"
            "Access-Control-Allow-Headers: Content-Type, Authorization\r\n"
            "Content-Length: 0\r\n"
            "Connection: close\r\n\r\n";

        sendAll(client, response);
        return true;
    }

    if (req.method != "GET") {
        sendJson(client, 400, R"({"error":"method not allowed"})");
        return true;
    }

    if (req.path == "/health") {
        sendJson(
            client,
            200,
            R"({"status":"ok","service":"cpp-feed"})"
        );
        return true;
    }

    if (req.path.rfind("/feed/", 0) != 0) {
        sendJson(client, 404, R"({"error":"not found"})");
        return true;
    }

    std::string rest = req.path.substr(6);
    auto slash = rest.find('/');

    if (slash == std::string::npos) {
        sendJson(client, 400, R"({"error":"missing ident"})");
        return true;
    }

    std::string surface = rest.substr(0, slash);
    std::string ident = rest.substr(slash + 1);

    if (surface.empty() || ident.empty()) {
        sendJson(
            client,
            400,
            R"({"error":"invalid surface or ident"})"
        );
        return true;
    }

    if (surface == "search" && !req.query.empty()) {
        ident = std::to_string(
            std::hash<std::string>{}(req.query)
        );
    }

    std::string key;

    if (isMomentsSurface(surface)) {
        std::string sub = surface.substr(8);
        key = "usanex:cache:moments:" + sub + ":" + ident;
    } else {
        key = "usanex:feed:" + surface + ":" + ident;
    }

    Logger::info("Feed cache lookup: %s", key.c_str());

    serveRedisCache(client, redisUrl, key);
    return true;
}
