
#include "feed_server.hpp"
#include "redis_client.hpp"
#include "job_processor.hpp"
#include "logger.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <exception>
#include <cerrno>
#include <cstdio>

// Escape JSON error messages safely.
static std::string jsonEscape(const std::string& input) {
    std::string output;

    for (unsigned char c : input) {
        switch (c) {
            case '"':  output += "\\\""; break;
            case '\\': output += "\\\\"; break;
            case '\n': output += "\\n"; break;
            case '\r': output += "\\r"; break;
            case '\t': output += "\\t"; break;

            default:
                if (c < 0x20) {
                    char buffer[7];
                    std::snprintf(buffer, sizeof(buffer), "\\u%04x", c);
                    output += buffer;
                } else {
                    output += static_cast<char>(c);
                }
        }
    }

    return output;
}

// Redis Cloud media job worker.
static void workerLoop(const std::string& url) {
    const std::string queue = "usanex:jobs:media";
    const std::string results = "usanex:jobs:media:results";

    while (true) {
        try {
            Logger::info("Connecting to Redis Cloud...");

            RedisClient redis(url);
            JobProcessor processor(redis);

            Logger::info("Redis Cloud connected. Worker started.");

            while (true) {
                std::string jobJson;

                try {
                    jobJson = redis.blpop(queue, 5);
                } catch (const std::exception& e) {
                    Logger::error("BLPOP failed: %s", e.what());
                    std::this_thread::sleep_for(std::chrono::seconds(2));
                    continue;
                }

                if (jobJson.empty()) {
                    continue;
                }

                Logger::info(
                    "Processing job: %.200s",
                    jobJson.c_str()
                );

                std::string resultJson;

                try {
                    resultJson = processor.process(jobJson);
                } catch (const std::exception& e) {
                    resultJson =
                        std::string("{\"success\":false,\"error\":\"") +
                        jsonEscape(e.what()) + "\"}";
                }

                try {
                    redis.lpush(results, resultJson);
                } catch (const std::exception& e) {
                    Logger::error(
                        "LPUSH result failed: %s",
                        e.what()
                    );
                }

                Logger::info(
                    "Result: %.200s",
                    resultJson.c_str()
                );
            }

        } catch (const std::exception& e) {
            Logger::error(
                "Redis Cloud worker error: %s",
                e.what()
            );

            Logger::warn(
                "Retrying Redis Cloud connection in 5 seconds..."
            );

            std::this_thread::sleep_for(std::chrono::seconds(5));
        }
    }
}

// Render health response.
static void sendHealthResponse(int client) {
    const char* body =
        "{\"status\":\"ok\",\"service\":\"usanex-media-worker\"}";

    std::string response =
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: " + std::to_string(std::strlen(body)) + "\r\n"
        "Connection: close\r\n"
        "\r\n" + std::string(body);

    send(client, response.c_str(), response.size(), 0);
}

// Send 404 response.
static void sendNotFoundResponse(int client) {
    const char* body = "{\"error\":\"Not found\"}";

    std::string response =
        "HTTP/1.1 404 Not Found\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: " + std::to_string(std::strlen(body)) + "\r\n"
        "Connection: close\r\n"
        "\r\n" + std::string(body);

    send(client, response.c_str(), response.size(), 0);
}

// Single public HTTP server for health and feed APIs.
static int startHttpServer(int port) {
    int server = socket(AF_INET, SOCK_STREAM, 0);

    if (server < 0) {
        Logger::error(
            "Could not create HTTP socket: %s",
            std::strerror(errno)
        );
        return -1;
    }

    int reuse = 1;
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(static_cast<unsigned short>(port));

    if (bind(
            server,
            reinterpret_cast<sockaddr*>(&address),
            sizeof(address)
        ) < 0) {

        Logger::error(
            "HTTP bind failed on port %d: %s",
            port,
            std::strerror(errno)
        );

        close(server);
        return -1;
    }

    if (listen(server, 20) < 0) {
        Logger::error(
            "HTTP listen failed: %s",
            std::strerror(errno)
        );

        close(server);
        return -1;
    }

    Logger::info("HTTP server listening on port %d", port);

    while (true) {
        int client = accept(server, nullptr, nullptr);

        if (client < 0) {
            if (errno == EINTR) {
                continue;
            }

            Logger::error(
                "HTTP accept failed: %s",
                std::strerror(errno)
            );

            continue;
        }

        char request[8192]{};

        ssize_t received = recv(
            client,
            request,
            sizeof(request) - 1,
            0
        );

        if (received <= 0) {
            close(client);
            continue;
        }

        request[received] = '\0';

        bool isHealthRequest =
            std::strncmp(request, "GET /health ", 12) == 0 ||
            std::strncmp(request, "GET / ", 6) == 0;

        bool isFeedRequest =
            std::strncmp(request, "GET /feed/", 10) == 0 ||
            std::strncmp(request, "OPTIONS /feed/", 14) == 0;

        if (isHealthRequest) {
            sendHealthResponse(client);

        } else if (isFeedRequest) {

            // Feed cache reads use Redis Cloud.
            const char* redisUrl =
                std::getenv("REDIS_CLOUD_URL");

            if (!redisUrl || std::strlen(redisUrl) == 0) {
                Logger::error(
                    "REDIS_CLOUD_URL is not configured for feed API"
                );

                sendNotFoundResponse(client);
            } else {
                handleFeedRequest(
                    client,
                    std::string(redisUrl),
                    request,
                    static_cast<int>(received)
                );
            }

        } else {
            sendNotFoundResponse(client);
        }

        close(client);
    }

    close(server);
    return 0;
}

int main() {

    // All media queues and feed cache use Redis Cloud.
    const char* redisUrl =
        std::getenv("REDIS_CLOUD_URL");

    if (!redisUrl || std::strlen(redisUrl) == 0) {
        Logger::error(
            "REDIS_CLOUD_URL environment variable is not set"
        );

        return 1;
    }

    int port = 10000;

    const char* portEnv = std::getenv("PORT");

    if (portEnv && std::strlen(portEnv) > 0) {
        char* end = nullptr;

        long parsedPort = std::strtol(portEnv, &end, 10);

        if (
            end == portEnv ||
            *end != '\0' ||
            parsedPort < 1 ||
            parsedPort > 65535
        ) {
            Logger::error(
                "Invalid PORT environment variable: %s",
                portEnv
            );

            return 1;
        }

        port = static_cast<int>(parsedPort);
    }

    Logger::info("USANEX Media Worker starting...");
    Logger::info("Redis provider: Redis Cloud");
    Logger::info("Redis queue: usanex:jobs:media");
    Logger::info("Redis results: usanex:jobs:media:results");
    Logger::info("HTTP port: %d", port);

    const std::string redisUrlCopy(redisUrl);

    // Background Redis Cloud media job worker.
    std::thread worker(workerLoop, redisUrlCopy);
    worker.detach();

    // Main thread serves health and feed endpoints.
    if (startHttpServer(port) < 0) {
        Logger::error("HTTP server failed to start");
        return 1;
    }

    return 0;
}
