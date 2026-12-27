#include "redis/redis_url.hpp"

#include <stdexcept>

namespace {

std::string urlDecode(const std::string& input) {
    std::string output;

    for (size_t i = 0; i < input.size(); ++i) {
        if (input[i] != '%' || i + 2 >= input.size()) {
            output += input[i];
            continue;
        }

        try {
            output += static_cast<char>(
                std::stoi(input.substr(i + 1, 2), nullptr, 16));
            i += 2;
        } catch (...) {
            throw std::runtime_error("Invalid Redis URL encoding");
        }
    }

    return output;
}

void parseCredentials(const std::string& auth, RedisConfig& config) {
    const size_t colon = auth.find(':');

    if (colon == std::string::npos) {
        config.password = urlDecode(auth);
        return;
    }

    config.username = urlDecode(auth.substr(0, colon));
    config.password = urlDecode(auth.substr(colon + 1));
}

void parseHostPort(const std::string& authority, RedisConfig& config) {
    const size_t colon = authority.rfind(':');
    config.host = authority.substr(0, colon);

    if (colon != std::string::npos) {
        const std::string portText = authority.substr(colon + 1);

        if (portText.empty()) {
            throw std::runtime_error("Redis port is empty");
        }

        size_t consumed = 0;
        const int port = std::stoi(portText, &consumed);

        if (consumed != portText.size() || port < 1 || port > 65535) {
            throw std::runtime_error("Invalid Redis port");
        }

        config.port = port;
    }

    if (config.host.empty()) {
        throw std::runtime_error("Redis hostname is empty");
    }
}

} // namespace

RedisConfig parseRedisUrl(const std::string& url) {
    const size_t schemeEnd = url.find("://");

    if (schemeEnd == std::string::npos) {
        throw std::runtime_error("Invalid Redis URL scheme");
    }

    const std::string scheme = url.substr(0, schemeEnd);

    if (scheme != "redis" && scheme != "rediss") {
        throw std::runtime_error("Unsupported Redis URL scheme");
    }

    RedisConfig config;
    config.tls = scheme == "rediss";

    // Drop the database path and query parameters.
    const std::string rest = url.substr(schemeEnd + 3);
    std::string authority = rest.substr(0, rest.find_first_of("/?"));

    const size_t at = authority.rfind('@');

    if (at != std::string::npos) {
        parseCredentials(authority.substr(0, at), config);
        authority = authority.substr(at + 1);
    }

    parseHostPort(authority, config);
    return config;
}
