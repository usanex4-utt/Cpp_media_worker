#pragma once

#include <string>

struct UploadThingConfig {
    std::string appId;
    std::string apiKey;
};

// Decodes the base64 JSON token in UPLOADTHING_TOKEN.
bool loadUploadThingConfig(UploadThingConfig& config);
