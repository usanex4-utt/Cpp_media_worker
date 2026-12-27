#pragma once

#include <nlohmann/json.hpp>

#include <string>

// Uploads a file to UploadThing. On success fills result with url, fileKey,
// fileName, fileSize and mimeType; on failure leaves it untouched.
bool uploadToUploadThing(
    const std::string& filePath,
    const std::string& mimeType,
    nlohmann::json& result
);
