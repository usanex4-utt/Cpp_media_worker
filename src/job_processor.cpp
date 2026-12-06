
#include "job_processor.hpp"
#include "logger.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <filesystem>
#include <sstream>
#include <iomanip>
#include <cerrno>
#include <sys/wait.h>

using nlohmann::json;

namespace {

// =========================================================
// Execute command safely using popen
// =========================================================

struct CommandResult {
    std::string output;
    int exitCode = -1;
};

CommandResult runCommand(const std::string& cmd) {

    CommandResult result;

    std::array<char, 4096> buffer{};

    FILE* pipe = popen(cmd.c_str(), "r");

    if (!pipe) {
        return result;
    }

    while (fgets(buffer.data(), buffer.size(), pipe)) {
        result.output += buffer.data();
    }

    int status = pclose(pipe);

    if (status != -1 && WIFEXITED(status)) {
        result.exitCode = WEXITSTATUS(status);
    }

    return result;
}

// =========================================================
// Shell argument escaping
// =========================================================

std::string shellEscape(const std::string& value) {

    std::string escaped = "'";

    for (char c : value) {

        if (c == '\'') {
            escaped += "'\\''";
        } else {
            escaped += c;
        }
    }

    escaped += "'";

    return escaped;
}

// =========================================================
// Check output file
// =========================================================

bool fileExists(const std::string& path) {

    std::error_code ec;

    return std::filesystem::is_regular_file(path, ec) &&
           !ec &&
           std::filesystem::file_size(path, ec) > 0 &&
           !ec;
}

// =========================================================
// FFmpeg execution
// =========================================================

bool executeFFmpeg(const std::string& command) {

    CommandResult result = runCommand(command);

    return result.exitCode == 0;
}

} // namespace

// =========================================================
// MAIN JOB PROCESSOR
// =========================================================

std::string JobProcessor::process(const std::string& jobJson) {

    json job;

    try {

        job = json::parse(jobJson);

    } catch (const std::exception&) {

        return R"({"success":false,"error":"invalid json"})";
    }

    if (!job.is_object()) {
        return R"({"success":false,"error":"job must be a JSON object"})";
    }

    std::string type = job.value("type", "");

    if (type == "thumbnail") {
        return handleThumbnail(jobJson);
    }

    if (type == "thumbnail_batch") {
        return handleThumbnailBatch(jobJson);
    }

    if (type == "transcode") {
        return handleTranscode(jobJson);
    }

    if (type == "scoring") {
        return handleScoring(jobJson);
    }

    return R"({"success":false,"error":"unknown job type"})";
}

// =========================================================
// SINGLE THUMBNAIL
// =========================================================

std::string JobProcessor::handleThumbnail(
    const std::string& jobJson
) {

    try {

        auto job = json::parse(jobJson);

        std::string input = job.value("inputPath", "");
        std::string output = job.value("outputPath", "");

        if (input.empty() || output.empty()) {

            return R"({"success":false,"error":"missing paths"})";
        }

        std::string cmd =
            "ffmpeg -y -ss 1 -i " +
            shellEscape(input) +
            " -frames:v 1 -q:v 2 " +
            shellEscape(output) +
            " -loglevel error";

        bool ok = executeFFmpeg(cmd) && fileExists(output);

        json result = {
            {"success", ok},
            {"outputPath", output},
            {"type", "thumbnail"}
        };

        if (!ok) {
            result["error"] = "thumbnail generation failed";
        }

        return result.dump();

    } catch (const std::exception& e) {

        json result = {
            {"success", false},
            {"error", e.what()}
        };

        return result.dump();
    }
}

// =========================================================
// BATCH THUMBNAILS
// =========================================================

std::string JobProcessor::handleThumbnailBatch(
    const std::string& jobJson
) {

    try {

        auto job = json::parse(jobJson);

        std::string input = job.value("inputPath", "");
        std::string outputDir = job.value("outputDir", "");

        int reelId = job.value("reelId", 0);

        if (input.empty() || outputDir.empty()) {

            return R"({"success":false,"error":"missing paths"})";
        }

        if (reelId <= 0) {

            return R"({"success":false,"error":"invalid reelId"})";
        }

        if (!std::filesystem::exists(input)) {

            return R"({"success":false,"error":"input file not found"})";
        }

        // -------------------------------------------------
        // CREATE OUTPUT DIRECTORY
        // -------------------------------------------------

        std::error_code ec;

        std::filesystem::create_directories(outputDir, ec);

        if (ec) {

            json result = {
                {"success", false},
                {"error", "failed to create output directory"}
            };

            return result.dump();
        }

        // -------------------------------------------------
        // THUMBNAIL TIMESTAMPS
        // -------------------------------------------------

        const std::vector<double> timestamps = {
            1.0,
            3.0,
            5.0,
            8.0,
            12.0
        };

        json results = json::array();

        json failures = json::array();

        // -------------------------------------------------
        // GENERATE THUMBNAILS
        // -------------------------------------------------

        for (size_t i = 0; i < timestamps.size(); ++i) {

            std::ostringstream filename;

            filename
                << "reel_"
                << reelId
                << "_"
                << i
                << ".jpg";

            std::string output =
                (std::filesystem::path(outputDir) /
                 filename.str()).string();

            std::ostringstream timestamp;

            timestamp << std::fixed
                      << std::setprecision(2)
                      << timestamps[i];

            std::string cmd =
                "ffmpeg -y -ss " +
                timestamp.str() +
                " -i " +
                shellEscape(input) +
                " -frames:v 1 -q:v 2 " +
                shellEscape(output) +
                " -loglevel error";

            bool ok = executeFFmpeg(cmd) &&
                      fileExists(output);

            if (ok) {

                results.push_back({
                    {"index", i},
                    {"timestamp", timestamps[i]},
                    {"path", output}
                });

            } else {

                failures.push_back({
                    {"index", i},
                    {"timestamp", timestamps[i]},
                    {"error", "thumbnail generation failed"}
                });

            }
        }

        // -------------------------------------------------
        // RESPONSE
        // -------------------------------------------------

        json response = {

            {"success", !results.empty()},

            {"type", "thumbnail_batch"},

            {"reelId", reelId},

            {"total", timestamps.size()},

            {"generated", results.size()},

            {"failed", failures.size()},

            {"thumbnails", results},

            {"failures", failures}
        };

        return response.dump();

    } catch (const std::exception& e) {

        json response = {
            {"success", false},
            {"error", e.what()},
            {"type", "thumbnail_batch"}
        };

        return response.dump();
    }
}

// =========================================================
// VIDEO TRANSCODING
// =========================================================

std::string JobProcessor::handleTranscode(
    const std::string& jobJson
) {

    try {

        auto job = json::parse(jobJson);

        std::string input = job.value("inputPath", "");
        std::string output = job.value("outputPath", "");

        if (input.empty() || output.empty()) {

            return R"({"success":false,"error":"missing paths"})";
        }

        std::string cmd =
            "ffmpeg -y -i " +
            shellEscape(input) +
            " -c:v libx264 -preset fast -crf 23 "
            "-c:a aac " +
            shellEscape(output) +
            " -loglevel error";

        bool ok = executeFFmpeg(cmd) && fileExists(output);

        json result = {
            {"success", ok},
            {"outputPath", output},
            {"type", "transcode"}
        };

        if (!ok) {
            result["error"] = "video transcoding failed";
        }

        return result.dump();

    } catch (const std::exception& e) {

        json result = {
            {"success", false},
            {"error", e.what()}
        };

        return result.dump();
    }
}

// =========================================================
// REEL SCORING
// =========================================================

std::string JobProcessor::handleScoring(
    const std::string& jobJson
) {

    try {

        auto job = json::parse(jobJson);

        int reelId = job.value("reelId", 0);

        if (reelId <= 0) {

            return R"({"success":false,"error":"invalid reelId"})";
        }

        double score = 0.5;

        json result = {

            {"success", true},

            {"type", "scoring"},

            {"reelId", reelId},

            {"score", score}

        };

        return result.dump();

    } catch (const std::exception& e) {

        json result = {
            {"success", false},
            {"error", e.what()}
        };

        return result.dump();
    }
}
