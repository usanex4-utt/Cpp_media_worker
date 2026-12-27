#include "http/http_response.hpp"

#include <sys/socket.h>

#include <cerrno>

namespace {

const char* const kCorsHeaders =
    "Access-Control-Allow-Origin: *\r\n"
    "Access-Control-Allow-Methods: GET, OPTIONS\r\n"
    "Access-Control-Allow-Headers: Content-Type, Authorization\r\n";

void sendAll(int fd, const std::string& data) {
    size_t sent = 0;

    while (sent < data.size()) {
        // MSG_NOSIGNAL: a client that disconnects must not kill the process.
        const ssize_t n = ::send(
            fd, data.data() + sent, data.size() - sent, MSG_NOSIGNAL);

        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return;

        sent += static_cast<size_t>(n);
    }
}

const char* reasonPhrase(int status) {
    switch (status) {
        case 200: return "OK";
        case 400: return "Bad Request";
        case 404: return "Not Found";
        case 500: return "Internal Server Error";
        default:  return "Error";
    }
}

} // namespace

void sendJson(int client, int status, const std::string& body, bool cors) {
    std::string response =
        "HTTP/1.1 " + std::to_string(status) + " " + reasonPhrase(status) +
        "\r\nContent-Type: application/json" +
        (cors ? "; charset=utf-8" : "") +
        "\r\nContent-Length: " + std::to_string(body.size()) + "\r\n";

    if (cors) response += kCorsHeaders;

    response += "Connection: close\r\n\r\n";
    response += body;
    sendAll(client, response);
}

void sendPreflight(int client) {
    sendAll(client,
        std::string("HTTP/1.1 204 No Content\r\n") + kCorsHeaders +
        "Content-Length: 0\r\nConnection: close\r\n\r\n");
}
