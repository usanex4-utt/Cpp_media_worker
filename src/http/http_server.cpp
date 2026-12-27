#include "http/http_server.hpp"
#include "http/feed_handler.hpp"
#include "http/http_response.hpp"
#include "core/logger.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

namespace {

bool startsWith(const std::string& value, const char* prefix) {
    return value.rfind(prefix, 0) == 0;
}

int openListenSocket(int port) {
    const int server = socket(AF_INET, SOCK_STREAM, 0);

    if (server < 0) {
        Logger::error("Could not create HTTP socket: %s", std::strerror(errno));
        return -1;
    }

    const int reuse = 1;
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(static_cast<unsigned short>(port));

    if (bind(server, reinterpret_cast<sockaddr*>(&address),
             sizeof(address)) < 0) {
        Logger::error(
            "HTTP bind failed on port %d: %s", port, std::strerror(errno));
        close(server);
        return -1;
    }

    if (listen(server, 20) < 0) {
        Logger::error("HTTP listen failed: %s", std::strerror(errno));
        close(server);
        return -1;
    }

    return server;
}

void handleClient(int client, const std::string& redisUrl) {
    char buffer[8192];
    const ssize_t received = recv(client, buffer, sizeof(buffer) - 1, 0);

    if (received <= 0) return;

    const std::string request(buffer, static_cast<size_t>(received));

    if (startsWith(request, "GET /health ") || startsWith(request, "GET / ")) {
        sendJson(client, 200,
            R"({"status":"ok","service":"usanex-media-worker"})");
    } else if (startsWith(request, "GET /feed/") ||
               startsWith(request, "OPTIONS /feed/")) {
        handleFeedRequest(client, redisUrl, request);
    } else {
        sendJson(client, 404, R"({"error":"Not found"})");
    }
}

} // namespace

bool runHttpServer(int port, const std::string& redisUrl) {
    const int server = openListenSocket(port);

    if (server < 0) return false;

    Logger::info("HTTP server listening on port %d", port);

    while (true) {
        const int client = accept(server, nullptr, nullptr);

        if (client < 0) {
            if (errno != EINTR) {
                Logger::error("HTTP accept failed: %s", std::strerror(errno));
            }
            continue;
        }

        handleClient(client, redisUrl);
        close(client);
    }
}
