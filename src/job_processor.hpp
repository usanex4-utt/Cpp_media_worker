
#pragma once

#include <string>
#include "redis_client.hpp"
#include <nlohmann/json.hpp>

class JobProcessor {
public:
    explicit JobProcessor(RedisClient& redis) : redis_(redis) {}

    // Process one job JSON; returns result JSON string.
    std::string process(const std::string& jobJson);

private:
    RedisClient& redis_;

    std::string handleThumbnailBatch(const std::string& jobJson);
    std::string handleThumbnail(const std::string& jobJson);
    std::string handleTranscode(const std::string& jobJson);
    std::string handleScoring(const std::string& jobJson);
    std::string handleWatermarkDownload(const std::string& jobJson);

    // Download remote HTTP/HTTPS media to a local file.
    bool downloadFile(
        const std::string& url,
        const std::string& outputPath
    );

    // Upload a processed file to UploadThing.
    bool uploadToUploadThing(
        const std::string& filePath,
        const std::string& mimeType,
        nlohmann::json& uploadResult
    );
};
