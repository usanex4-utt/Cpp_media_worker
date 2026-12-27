#include "jobs/job_handlers.hpp"
#include "core/files.hpp"
#include "media/ffmpeg.hpp"
#include "net/http_client.hpp"
#include "net/uploadthing.hpp"

#include <filesystem>
#include <iomanip>
#include <sstream>
#include <vector>

using nlohmann::json;

namespace {

// One thumbnail per reel, captured at 1 second.
const std::vector<double> kTimestamps = {1.0};

std::string formatSeconds(double seconds) {
    std::ostringstream text;
    text << std::fixed << std::setprecision(2) << seconds;
    return text.str();
}

void generateThumbnails(
    const std::string& input,
    const std::filesystem::path& outputDir,
    int reelId,
    json& results,
    json& failures
) {
    for (size_t i = 0; i < kTimestamps.size(); ++i) {
        const std::string output = (outputDir /
            ("reel_" + std::to_string(reelId) + "_" +
             std::to_string(i) + ".jpg")).string();

        json entry = {{"index", i}, {"timestamp", kTimestamps[i]}};

        if (!extractFrame(input, formatSeconds(kTimestamps[i]), output)) {
            entry["error"] = "thumbnail generation failed";
            failures.push_back(entry);
            continue;
        }

        json upload = json::object();

        if (!uploadToUploadThing(output, "image/jpeg", upload)) {
            entry["error"] = "thumbnail upload failed";
            entry["uploadError"] = upload.value("error", "unknown error");
            failures.push_back(entry);
            continue;
        }

        entry["path"] = output;
        entry["url"] = upload.value("url", "");
        entry["fileKey"] = upload.value("fileKey", "");
        results.push_back(entry);
    }
}

} // namespace

std::string handleThumbnailBatch(const json& job) {
    try {
        std::string input = job.value("inputPath", "");
        const std::string outputDir = job.value("outputDir", "");
        const int reelId = job.value("reelId", 0);

        if (input.empty() || outputDir.empty()) {
            return R"({"success":false,"error":"missing paths"})";
        }

        if (reelId <= 0) {
            return R"({"success":false,"error":"invalid reelId"})";
        }

        std::error_code ec;
        std::filesystem::create_directories(outputDir, ec);

        if (ec) {
            return R"({"success":false,"error":"failed to create output directory"})";
        }

        TempFile source;

        if (isRemoteUrl(input)) {
            const std::string name = "reel_" + std::to_string(reelId) +
                "_source_" + timestampSuffix() + ".mp4";
            source.reset((std::filesystem::path(outputDir) / name).string());

            if (!downloadFile(input, source.path())) {
                return json{
                    {"success", false},
                    {"type", "thumbnail_batch"},
                    {"reelId", reelId},
                    {"error", "remote video download failed"}
                }.dump();
            }

            input = source.path();
        }

        if (!fileExists(input)) {
            return R"({"success":false,"error":"input file not found"})";
        }

        json results = json::array();
        json failures = json::array();
        generateThumbnails(input, outputDir, reelId, results, failures);

        return json{
            {"success", !results.empty()},
            {"type", "thumbnail_batch"},
            {"reelId", reelId},
            {"total", kTimestamps.size()},
            {"generated", results.size()},
            {"failed", failures.size()},
            {"thumbnails", results},
            {"failures", failures}
        }.dump();
    } catch (const std::exception& e) {
        return json{
            {"success", false},
            {"error", e.what()},
            {"type", "thumbnail_batch"}
        }.dump();
    }
}
