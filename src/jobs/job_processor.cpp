#include "jobs/job_processor.hpp"
#include "jobs/job_handlers.hpp"

#include <chrono>
#include <filesystem>

using nlohmann::json;

std::string timestampSuffix() {
    return std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count());
}

bool ensureParentDirectory(const std::string& filePath) {
    const auto parent = std::filesystem::path(filePath).parent_path();
    if (parent.empty()) return true;

    std::error_code ec;
    std::filesystem::create_directories(parent, ec);
    return !ec;
}

std::string handleScoring(const json& job) {
    try {
        const int reelId = job.value("reelId", 0);

        if (reelId <= 0) {
            return R"({"success":false,"error":"invalid reelId"})";
        }

        // Fixed placeholder score.
        return json{
            {"success", true},
            {"type", "scoring"},
            {"reelId", reelId},
            {"score", 0.5}
        }.dump();
    } catch (const std::exception& e) {
        return json{{"success", false}, {"error", e.what()}}.dump();
    }
}

std::string processJob(const std::string& jobJson) {
    const json job = json::parse(jobJson, nullptr, false);

    if (job.is_discarded()) {
        return R"({"success":false,"error":"invalid json"})";
    }

    if (!job.is_object()) {
        return R"({"success":false,"error":"job must be a JSON object"})";
    }

    const std::string type = job.value("type", "");

    if (type == "thumbnail") return handleThumbnail(job);
    if (type == "thumbnail_batch") return handleThumbnailBatch(job);
    if (type == "transcode") return handleTranscode(job);
    if (type == "watermark_download") return handleWatermarkDownload(job);
    if (type == "scoring") return handleScoring(job);

    return R"({"success":false,"error":"unknown job type"})";
}
