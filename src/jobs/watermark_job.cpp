#include "jobs/job_handlers.hpp"
#include "core/files.hpp"
#include "media/ffmpeg.hpp"
#include "net/http_client.hpp"
#include "net/uploadthing.hpp"

#include <filesystem>
#include <fstream>
#include <stdexcept>

using nlohmann::json;

namespace {

void writeTextFile(const std::string& path, const std::string& text) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);

    if (!file) {
        throw std::runtime_error("failed to create watermark text file");
    }

    file << text;

    if (!file.good()) {
        throw std::runtime_error("failed to write watermark text");
    }
}

} // namespace

std::string handleWatermarkDownload(const json& job) {
    int reelId = 0;
    int downloadId = 0;

    const auto failure = [&](const char* message) {
        return json{
            {"success", false},
            {"type", "watermark_download"},
            {"reelId", reelId},
            {"downloadId", downloadId},
            {"error", message}
        }.dump();
    };

    try {
        reelId = job.value("reelId", 0);
        downloadId = job.value("downloadId", 0);

        const std::string input = job.value("inputPath", "");
        const std::string outputPath = job.value("outputPath", "");
        const std::string username = job.value("username", "");

        if (reelId <= 0 || downloadId <= 0 || input.empty() ||
            outputPath.empty() || username.empty()) {
            return failure("invalid watermark download job");
        }

        if (!isRemoteUrl(input)) return failure("invalid source URL");

        // All three files are removed when the job ends.
        const TempFile output(outputPath);

        std::error_code ec;
        std::filesystem::create_directories(
            std::filesystem::path(outputPath).parent_path(), ec);

        if (ec) throw std::runtime_error("failed to create output directory");

        const TempFile source(outputPath + ".source.mp4");
        const TempFile watermark(outputPath + ".watermark.txt");

        if (!downloadFile(input, source.path())) {
            throw std::runtime_error("source video download failed");
        }

        writeTextFile(watermark.path(), username);

        if (!addWatermark(source.path(), watermark.path(), outputPath)) {
            throw std::runtime_error("username watermark processing failed");
        }

        json upload = json::object();

        if (!uploadToUploadThing(outputPath, "video/mp4", upload)) {
            return failure("watermarked video upload failed");
        }

        return json{
            {"success", true},
            {"type", "watermark_download"},
            {"reelId", reelId},
            {"downloadId", downloadId},
            {"url", upload.value("url", "")},
            {"fileKey", upload.value("fileKey", "")}
        }.dump();
    } catch (const std::exception& e) {
        return failure(e.what());
    }
}
