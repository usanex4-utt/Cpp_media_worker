#include "jobs/job_handlers.hpp"
#include "core/files.hpp"
#include "media/ffmpeg.hpp"
#include "net/http_client.hpp"

using nlohmann::json;

std::string handleThumbnail(const json& job) {
    try {
        std::string input = job.value("inputPath", "");
        const std::string output = job.value("outputPath", "");

        if (input.empty() || output.empty()) {
            return R"({"success":false,"error":"missing paths"})";
        }

        if (!ensureParentDirectory(output)) {
            return R"({"success":false,"error":"failed to create output directory"})";
        }

        TempFile source;

        if (isRemoteUrl(input)) {
            source.reset(output + ".source_" + timestampSuffix() + ".mp4");

            if (!downloadFile(input, source.path())) {
                return R"({"success":false,"error":"remote video download failed"})";
            }

            input = source.path();
        }

        const bool ok = extractFrame(input, "1", output);

        json result = {
            {"success", ok},
            {"outputPath", output},
            {"type", "thumbnail"}
        };

        if (!ok) result["error"] = "thumbnail generation failed";

        return result.dump();
    } catch (const std::exception& e) {
        return json{{"success", false}, {"error", e.what()}}.dump();
    }
}
