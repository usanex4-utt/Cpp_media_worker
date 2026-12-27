#include "jobs/job_handlers.hpp"
#include "core/files.hpp"
#include "media/ffmpeg.hpp"
#include "net/http_client.hpp"
#include "net/uploadthing.hpp"

using nlohmann::json;

std::string handleTranscode(const json& job) {
    int reelId = 0;

    try {
        reelId = job.value("reelId", 0);
        std::string input = job.value("inputPath", "");
        const std::string output = job.value("outputPath", "");

        json result = {
            {"success", false},
            {"type", "transcode"},
            {"reelId", reelId}
        };

        const auto fail = [&result](const char* message) {
            result["error"] = message;
            return result.dump();
        };

        if (reelId <= 0) return fail("invalid reelId");
        if (input.empty() || output.empty()) return fail("missing paths");

        if (!ensureParentDirectory(output)) {
            return fail("failed to create output directory");
        }

        TempFile source;

        if (isRemoteUrl(input)) {
            source.reset(output + ".source_" + timestampSuffix() + ".mp4");

            if (!downloadFile(input, source.path())) {
                return fail("remote video download failed");
            }

            input = source.path();
        }

        const bool transcoded = transcodeToMp4(input, output);
        source.remove(); // free disk space before uploading
        result["outputPath"] = output;

        if (!transcoded) return fail("video transcoding failed");

        json upload = json::object();

        if (!uploadToUploadThing(output, "video/mp4", upload)) {
            result["uploadError"] = upload.value("error", "unknown error");
            return fail("video upload failed");
        }

        result["success"] = true;
        result["url"] = upload.value("url", "");
        result["fileKey"] = upload.value("fileKey", "");
        return result.dump();
    } catch (const std::exception& e) {
        return json{
            {"success", false},
            {"type", "transcode"},
            {"reelId", reelId},
            {"error", e.what()}
        }.dump();
    }
}
