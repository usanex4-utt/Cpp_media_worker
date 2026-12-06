
#include "feed_server.hpp"
#include "redis_client.hpp"
#include "logger.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <string>
#include <sstream>
#include <thread>
#include <functional>
#include <algorithm>

namespace {

struct Req {
    std::string method;
    std::string path;
    std::string query;
    bool valid = false;
};

// -----------------------------
// HTTP Request Parser
// -----------------------------
Req parseReq(const char* raw, int len) {
    Req r;

    if (!raw || len <= 0) {
        return r;
    }

    std::istringstream ss(std::string(raw, len));
    std::string line;

    if (!std::getline(ss, line)) {
        return r;
    }

    // Remove CR if present.
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }

    std::istringstream ls(line);
    std::string version;
    std::string target;

    if (!(ls >> r.method >> target >> version)) {
        return r;
    }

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

// -----------------------------
// Send All Bytes
// -----------------------------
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
            if (errno == EINTR) {
                continue;
            }

            return false;
        }

        if (n == 0) {
            return false;
        }

        sent += static_cast<size_t>(n);
    }

    return true;
}

// -----------------------------
// HTTP JSON Response
// -----------------------------
void sendJson(int fd, int status, const std::string& body) {

    std::string reason;

    switch (status) {
        case 200:
            reason = "OK";
            break;

        case 400:
            reason = "Bad Request";
            break;

        case 404:
            reason = "Not Found";
            break;

        case 500:
            reason = "Internal Server Error";
            break;

        default:
            reason = "Error";
            break;
    }

    std::string hdr =
        "HTTP/1.1 " + std::to_string(status) + " " + reason + "\r\n"
        "Content-Type: application/json; charset=utf-8\r\n"
        "Content-Length: " + std::to_string(body.size()) + "\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Access-Control-Allow-Methods: GET, OPTIONS\r\n"
        "Access-Control-Allow-Headers: Content-Type, Authorization\r\n"
        "Connection: close\r\n"
        "\r\n";

    sendAll(fd, hdr);
    sendAll(fd, body);
}

// -----------------------------
// Redis Cache Lookup
// -----------------------------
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

// -----------------------------
// Moments Surface Handler
// -----------------------------
bool isMomentsSurface(const std::string& surface) {

    return
        surface == "moments_storyrow" ||
        surface == "moments_feed" ||
        surface == "moments_mine" ||
        surface == "moments_archive";
}

void handleMomentsCache(
    int fd,
    const std::string& redisUrl,
    const std::string& surface,
    const std::string& ident
) {

    // moments_storyrow -> storyrow
    // moments_feed     -> feed
    // moments_mine     -> mine
    // moments_archive  -> archive

    std::string sub = surface.substr(8);

    std::string key =
        "usanex:cache:moments:" + sub + ":" + ident;

    Logger::info(
        "Moments cache lookup: %s",
        key.c_str()
    );

    serveRedisCache(fd, redisUrl, key);
}

// -----------------------------
// Client Handler
// -----------------------------
void handleClient(
    int fd,
    const std::string& redisUrl
) {

    char buf[8192] = {};

    ssize_t n = recv(
        fd,
        buf,
        sizeof(buf) - 1,
        0
    );

    if (n <= 0) {
        ::close(fd);
        return;
    }

    Req req = parseReq(
        buf,
        static_cast<int>(n)
    );

    // -----------------------------
    // Validate Request
    // -----------------------------
    if (!req.valid) {

        sendJson(
            fd,
            400,
            R"({"error":"bad request"})"
        );

        ::close(fd);
        return;
    }

    // CORS preflight
    if (req.method == "OPTIONS") {

        std::string response =
            "HTTP/1.1 204 No Content\r\n"
            "Access-Control-Allow-Origin: *\r\n"
            "Access-Control-Allow-Methods: GET, OPTIONS\r\n"
            "Access-Control-Allow-Headers: Content-Type, Authorization\r\n"
            "Content-Length: 0\r\n"
            "Connection: close\r\n\r\n";

        sendAll(fd, response);

        ::close(fd);
        return;
    }

    if (req.method != "GET") {

        sendJson(
            fd,
            400,
            R"({"error":"method not allowed"})"
        );

        ::close(fd);
        return;
    }

    // -----------------------------
    // Health Check
    // -----------------------------
    if (req.path == "/health") {

        sendJson(
            fd,
            200,
            R"({"status":"ok","service":"cpp-feed"})"
        );

        ::close(fd);
        return;
    }

    // -----------------------------
    // Validate Feed Path
    // -----------------------------
    if (req.path.rfind("/feed/", 0) != 0) {

        sendJson(
            fd,
            404,
            R"({"error":"not found"})"
        );

        ::close(fd);
        return;
    }

    // Expected:
    // /feed/{surface}/{ident}

    std::string rest = req.path.substr(6);

    auto slash = rest.find('/');

    if (slash == std::string::npos) {

        sendJson(
            fd,
            400,
            R"({"error":"missing ident"})"
        );

        ::close(fd);
        return;
    }

    std::string surface =
        rest.substr(0, slash);

    std::string ident =
        rest.substr(slash + 1);

    if (surface.empty() || ident.empty()) {

        sendJson(
            fd,
            400,
            R"({"error":"invalid surface or ident"})"
        );

        ::close(fd);
        return;
    }

    // -----------------------------
    // Search Cache
    // -----------------------------
    if (surface == "search" && !req.query.empty()) {

        ident = std::to_string(
            std::hash<std::string>{}(req.query)
        );
    }

    // -----------------------------
    // MOMENTS CACHE INTEGRATION
    // -----------------------------
    if (isMomentsSurface(surface)) {

        handleMomentsCache(
            fd,
            redisUrl,
            surface,
            ident
        );

        ::close(fd);
        return;
    }

    // -----------------------------
    // NORMAL FEED CACHE
    // -----------------------------
    std::string key =
        "usanex:feed:" + surface + ":" + ident;

    Logger::info(
        "Feed cache lookup: %s",
        key.c_str()
    );

    serveRedisCache(
        fd,
        redisUrl,
        key
    );

    ::close(fd);
}

// -----------------------------
// Server
// -----------------------------

} // namespace

int startFeedServer(
    int port,
    const std::string& redisUrl
) {

    int server = socket(
        AF_INET,
        SOCK_STREAM,
        0
    );

    if (server < 0) {

        Logger::error(
            "feed socket() failed: %s",
            std::strerror(errno)
        );

        return -1;
    }

    int reuse = 1;

    setsockopt(
        server,
        SOL_SOCKET,
        SO_REUSEADDR,
        &reuse,
        sizeof(reuse)
    );

    sockaddr_in addr{};

    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(
        static_cast<unsigned short>(port)
    );

    if (bind(
        server,
        reinterpret_cast<sockaddr*>(&addr),
        sizeof(addr)
    ) < 0) {

        Logger::error(
            "feed bind :%d failed: %s",
            port,
            std::strerror(errno)
        );

        ::close(server);
        return -1;
    }

    if (listen(server, 128) < 0) {

        Logger::error(
            "feed listen failed: %s",
            std::strerror(errno)
        );

        ::close(server);
        return -1;
    }

    Logger::info(
        "C++ feed server listening on :%d",
        port
    );

    while (true) {

        int client = accept(
            server,
            nullptr,
            nullptr
        );

        if (client < 0) {

            if (errno == EINTR) {
                continue;
            }

            Logger::error(
                "feed accept: %s",
                std::strerror(errno)
            );

            continue;
        }

        std::thread(
            handleClient,
            client,
            std::cref(redisUrl)
        ).detach();
    }

    ::close(server);

    return 0;
}
