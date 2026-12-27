#include "net/uploadthing_config.hpp"

#include <nlohmann/json.hpp>
#include <openssl/evp.h>

#include <cctype>
#include <cstdlib>
#include <vector>

bool loadUploadThingConfig(UploadThingConfig& config) {
    const char* token = std::getenv("UPLOADTHING_TOKEN");
    if (!token) return false;

    std::string encoded;

    for (const char* p = token; *p; ++p) {
        if (!std::isspace(static_cast<unsigned char>(*p))) encoded += *p;
    }

    if (encoded.empty()) return false;

    std::vector<unsigned char> decoded((encoded.size() * 3) / 4 + 4);

    int length = EVP_DecodeBlock(
        decoded.data(),
        reinterpret_cast<const unsigned char*>(encoded.data()),
        static_cast<int>(encoded.size()));

    if (length < 0) return false;

    // EVP_DecodeBlock counts padding as output bytes.
    while (!encoded.empty() && encoded.back() == '=') {
        --length;
        encoded.pop_back();
    }

    if (length <= 0) return false;

    try {
        const auto json = nlohmann::json::parse(
            decoded.begin(), decoded.begin() + length);

        config.appId = json.value("appId", "");
        config.apiKey = json.value("apiKey", "");
    } catch (...) {
        return false;
    }

    return !config.appId.empty() && !config.apiKey.empty();
}
