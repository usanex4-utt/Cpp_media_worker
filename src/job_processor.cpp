#include "job_processor.hpp"
#include "logger.hpp"

#include <nlohmann/json.hpp>
#include <curl/curl.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <filesystem>
#include <sstream>
#include <iomanip>
#include <fstream>
#include <cerrno>
#include <chrono>
#include <sys/wait.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/sha.h>

#include <cstdlib>
#include <cstdint>
#include <algorithm>
#include <cctype>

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

// =========================================================
// CURL FILE WRITE CALLBACK
// =========================================================

size_t curlWriteCallback(
    char* data,
    size_t size,
    size_t nmemb,
    void* userdata
) {

    auto* file = static_cast<std::ofstream*>(userdata);

    size_t bytes = size * nmemb;

    file->write(
        data,
        static_cast<std::streamsize>(bytes)
    );

    return file->good() ? bytes : 0;
}




// =========================================================
// CURL STRING RESPONSE CALLBACK
// =========================================================

size_t curlStringWriteCallback(
    char* data,
    size_t size,
    size_t nmemb,
    void* userdata
) {
    auto* response = static_cast<std::string*>(userdata);

    size_t bytes = size * nmemb;

    response->append(data, bytes);

    return bytes;
}

// =========================================================
// CURL INITIALIZATION
// =========================================================

bool initializeCurl() {

    static const CURLcode result =
        curl_global_init(CURL_GLOBAL_DEFAULT);

    return result == CURLE_OK;
}

// =========================================================
// CHECK REMOTE URL
// =========================================================


} // namespace

bool isRemoteUrl(const std::string& value) {

    return value.rfind("https://", 0) == 0 ||
           value.rfind("http://", 0) == 0;
}

// =========================================================
// UPLOADTHING CONFIGURATION
// =========================================================

bool getUploadThingConfig(
    std::string& appId,
    std::string& apiKey,
    std::string& region
) {
    const char* token = std::getenv("UPLOADTHING_TOKEN");

    if (!token || !*token) {
        return false;
    }

    std::string encoded(token);
    std::string cleaned;

    for (unsigned char c : encoded) {
        if (!std::isspace(c)) {
            cleaned.push_back(static_cast<char>(c));
        }
    }

    if (cleaned.empty()) {
        return false;
    }

    std::vector<unsigned char> decoded(
        (cleaned.size() * 3) / 4 + 4
    );

    int decodedLength = EVP_DecodeBlock(
        decoded.data(),
        reinterpret_cast<const unsigned char*>(cleaned.data()),
        static_cast<int>(cleaned.size())
    );

    if (decodedLength < 0) {
        return false;
    }

    while (!cleaned.empty() && cleaned.back() == '=') {
        --decodedLength;
        cleaned.pop_back();
    }

    if (decodedLength <= 0) {
        return false;
    }

    try {
        json config = json::parse(
            decoded.begin(),
            decoded.begin() + decodedLength
        );

        appId = config.value("appId", "");
        apiKey = config.value("apiKey", "");
        region = config.value("region", "");

        return !appId.empty() &&
               !apiKey.empty() &&
               !region.empty();

    } catch (...) {
        return false;
    }
}


bool JobProcessor::uploadToUploadThing(
    const std::string& filePath,
    const std::string& mimeType,
    json& uploadResult
) {
    if (!initializeCurl() || !fileExists(filePath)) {
        return false;
    }

    std::string appId;
    std::string apiKey;
    std::string region;

    if (!getUploadThingConfig(appId, apiKey, region)) {
        Logger::error("UploadThing configuration is missing or invalid");
        return false;
    }

    const std::string fileName =
        std::filesystem::path(filePath).filename().string();

    std::error_code ec;
    const auto fileSize =
        std::filesystem::file_size(filePath, ec);

    if (ec || fileSize == 0) {
        return false;
    }

    // -----------------------------------------
    // 1. Request signed upload URL
    // -----------------------------------------

    CURL* curl = curl_easy_init();

    if (!curl) {
        return false;
    }

    json prepareBody = {
        {"fileName", fileName},
        {"fileSize", fileSize},
        {"fileType", mimeType}
    };

    const std::string preparePayload =
        prepareBody.dump();

    std::string prepareResponse;

    struct curl_slist* prepareHeaders = nullptr;

    prepareHeaders = curl_slist_append(
        prepareHeaders,
        "Content-Type: application/json"
    );

    const std::string authHeader =
        "x-uploadthing-api-key: " + apiKey;

    prepareHeaders = curl_slist_append(
        prepareHeaders,
        authHeader.c_str()
    );

    curl_easy_setopt(
        curl,
        CURLOPT_URL,
        "https://api.uploadthing.com/v7/prepareUpload"
    );

    curl_easy_setopt(
        curl,
        CURLOPT_HTTPHEADER,
        prepareHeaders
    );

    curl_easy_setopt(
        curl,
        CURLOPT_POST,
        1L
    );

    curl_easy_setopt(
        curl,
        CURLOPT_POSTFIELDS,
        preparePayload.c_str()
    );

    curl_easy_setopt(
        curl,
        CURLOPT_POSTFIELDSIZE,
        static_cast<long>(preparePayload.size())
    );

    curl_easy_setopt(
        curl,
        CURLOPT_WRITEFUNCTION,
        curlStringWriteCallback
    );

    curl_easy_setopt(
        curl,
        CURLOPT_WRITEDATA,
        &prepareResponse
    );

    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 20L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);

    CURLcode prepareCode = curl_easy_perform(curl);

    long prepareStatus = 0;

    curl_easy_getinfo(
        curl,
        CURLINFO_RESPONSE_CODE,
        &prepareStatus
    );

    curl_slist_free_all(prepareHeaders);
    curl_easy_cleanup(curl);

    if (prepareCode != CURLE_OK ||
        prepareStatus < 200 ||
        prepareStatus >= 300) {
        Logger::error("UploadThing prepareUpload request failed");
        return false;
    }

    json prepared;

    try {
        prepared = json::parse(prepareResponse);
    } catch (...) {
        Logger::error("UploadThing returned invalid prepare response");
        return false;
    }

    const std::string uploadUrl =
        prepared.value("url", "");

    const std::string fileKey =
        prepared.value("key", "");

    if (uploadUrl.empty() || fileKey.empty()) {
        Logger::error("UploadThing prepare response missing URL or key");
        return false;
    }

    // -----------------------------------------
    // 2. Upload file using multipart PUT
    // -----------------------------------------

    curl = curl_easy_init();

    if (!curl) {
        return false;
    }

    std::string uploadResponse;

    curl_mime* mime = curl_mime_init(curl);

    if (!mime) {
        curl_easy_cleanup(curl);
        return false;
    }

    curl_mimepart* part = curl_mime_addpart(mime);

    curl_mime_name(part, "file");
    curl_mime_filedata(part, filePath.c_str());
    curl_mime_filename(part, fileName.c_str());
    curl_mime_type(part, mimeType.c_str());

    curl_easy_setopt(
        curl,
        CURLOPT_URL,
        uploadUrl.c_str()
    );

    curl_easy_setopt(
        curl,
        CURLOPT_CUSTOMREQUEST,
        "PUT"
    );

    curl_easy_setopt(
        curl,
        CURLOPT_MIMEPOST,
        mime
    );

    curl_easy_setopt(
        curl,
        CURLOPT_WRITEFUNCTION,
        curlStringWriteCallback
    );

    curl_easy_setopt(
        curl,
        CURLOPT_WRITEDATA,
        &uploadResponse
    );

    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 900L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);

    CURLcode uploadCode = curl_easy_perform(curl);

    long uploadStatus = 0;

    curl_easy_getinfo(
        curl,
        CURLINFO_RESPONSE_CODE,
        &uploadStatus
    );

    curl_mime_free(mime);
    curl_easy_cleanup(curl);

    if (uploadCode != CURLE_OK ||
        uploadStatus < 200 ||
        uploadStatus >= 300) {
        Logger::error("UploadThing file upload failed");
        return false;
    }

    // -----------------------------------------
    // 3. Build public file URL
    // -----------------------------------------

    std::string publicUrl =
        "https://" + appId + ".ufs.sh/f/" + fileKey;

    try {
        json uploaded = json::parse(uploadResponse);

        if (uploaded.is_object()) {
            if (uploaded.contains("ufsUrl") &&
                uploaded["ufsUrl"].is_string()) {
                publicUrl = uploaded["ufsUrl"].get<std::string>();
            } else if (uploaded.contains("url") &&
                       uploaded["url"].is_string()) {
                publicUrl = uploaded["url"].get<std::string>();
            }
        }
    } catch (...) {
        // Successful HTTP upload; use the known file key URL.
    }

    uploadResult = {
        {"success", true},
        {"url", publicUrl},
        {"fileKey", fileKey},
        {"fileName", fileName},
        {"fileSize", fileSize},
        {"mimeType", mimeType}
    };

    return true;
}


// =========================================================
// HMAC SHA256 HEX
// =========================================================

std::string hmacSha256Hex(
    const std::string& message,
    const std::string& secret
) {
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int digestLength = 0;

    unsigned char* result = HMAC(
        EVP_sha256(),
        secret.data(),
        static_cast<int>(secret.size()),
        reinterpret_cast<const unsigned char*>(message.data()),
        message.size(),
        digest,
        &digestLength
    );

    if (!result || digestLength == 0) {
        return "";
    }

    std::ostringstream output;

    output << std::hex
           << std::setfill('0');

    for (unsigned int i = 0; i < digestLength; ++i) {
        output << std::setw(2)
               << static_cast<unsigned int>(digest[i]);
    }

    return output.str();
}

// =========================================================
// MAIN JOB PROCESSOR
// =========================================================

std::string JobProcessor::process(
    const std::string& jobJson
) {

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

    if (type == "watermark_download") {
        return handleWatermarkDownload(jobJson);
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
    std::string downloadedInput;

    try {
        auto job = json::parse(jobJson);

        std::string input = job.value("inputPath", "");
        std::string output = job.value("outputPath", "");

        if (input.empty() || output.empty()) {
            return R"({"success":false,"error":"missing paths"})";
        }

        std::error_code ec;

        // Download remote video before FFmpeg processing.
        if (isRemoteUrl(input)) {
            auto timestamp =
                std::chrono::steady_clock::now()
                    .time_since_epoch()
                    .count();

            std::filesystem::path outputPath(output);

            std::filesystem::path parent = outputPath.parent_path();

            if (!parent.empty()) {
                std::filesystem::create_directories(parent, ec);

                if (ec) {
                    return R"({"success":false,"error":"failed to create output directory"})";
                }
            }

            downloadedInput =
                output + ".source_" + std::to_string(timestamp) + ".mp4";

            if (!downloadFile(input, downloadedInput)) {
                return R"({"success":false,"error":"remote video download failed"})";
            }

            input = downloadedInput;
        }

        std::filesystem::path outputPath(output);
        std::filesystem::path parent = outputPath.parent_path();

        if (!parent.empty()) {
            std::filesystem::create_directories(parent, ec);

            if (ec) {
                if (!downloadedInput.empty()) {
                    std::filesystem::remove(downloadedInput, ec);
                }

                return R"({"success":false,"error":"failed to create output directory"})";
            }
        }

        std::string cmd =
            "ffmpeg -y -ss 1 -i " +
            shellEscape(input) +
            " -frames:v 1 -q:v 2 " +
            shellEscape(output) +
            " -loglevel error";

        bool ok = executeFFmpeg(cmd) && fileExists(output);

        if (!downloadedInput.empty()) {
            std::filesystem::remove(downloadedInput, ec);
        }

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
        std::error_code ec;

        if (!downloadedInput.empty()) {
            std::filesystem::remove(downloadedInput, ec);
        }

        json result = {
            {"success", false},
            {"error", e.what()}
        };

        return result.dump();
    }
}
// =========================================================
// DOWNLOAD REMOTE FILE USING LIBCURL
// =========================================================

bool JobProcessor::downloadFile(
    const std::string& url,
    const std::string& outputPath
) {

    if (!isRemoteUrl(url)) {
        return false;
    }

    if (!initializeCurl()) {
        return false;
    }

    CURL* curl = curl_easy_init();

    if (!curl) {
        return false;
    }

    std::ofstream file(
        outputPath,
        std::ios::binary | std::ios::trunc
    );

    if (!file.is_open()) {

        curl_easy_cleanup(curl);

        return false;
    }

    curl_easy_setopt(
        curl,
        CURLOPT_URL,
        url.c_str()
    );

    curl_easy_setopt(
        curl,
        CURLOPT_WRITEFUNCTION,
        curlWriteCallback
    );

    curl_easy_setopt(
        curl,
        CURLOPT_WRITEDATA,
        &file
    );

    curl_easy_setopt(
        curl,
        CURLOPT_FOLLOWLOCATION,
        1L
    );

    curl_easy_setopt(
        curl,
        CURLOPT_MAXREDIRS,
        5L
    );

    curl_easy_setopt(
        curl,
        CURLOPT_CONNECTTIMEOUT,
        20L
    );

    curl_easy_setopt(
        curl,
        CURLOPT_TIMEOUT,
        600L
    );

    curl_easy_setopt(
        curl,
        CURLOPT_SSL_VERIFYPEER,
        1L
    );

    curl_easy_setopt(
        curl,
        CURLOPT_SSL_VERIFYHOST,
        2L
    );

    curl_easy_setopt(
        curl,
        CURLOPT_PROTOCOLS_STR,
        "http,https"
    );

    curl_easy_setopt(
        curl,
        CURLOPT_REDIR_PROTOCOLS_STR,
        "http,https"
    );

    curl_easy_setopt(
        curl,
        CURLOPT_USERAGENT,
        "USANEX-MediaWorker/1.0"
    );

    CURLcode result = curl_easy_perform(curl);

    long statusCode = 0;

    curl_easy_getinfo(
        curl,
        CURLINFO_RESPONSE_CODE,
        &statusCode
    );

    file.flush();

    bool writeOk = file.good();

    file.close();

    if (
        result != CURLE_OK ||
        statusCode < 200 ||
        statusCode >= 300 ||
        !writeOk
    ) {
        Logger::error(
            "Remote download failed. CURL=%d (%s), HTTP=%ld, writeOk=%d",
            static_cast<int>(result),
            curl_easy_strerror(result),
            statusCode,
            writeOk ? 1 : 0
        );

        curl_easy_cleanup(curl);

        std::error_code ec;
        std::filesystem::remove(outputPath, ec);

        return false;
    }

    curl_easy_cleanup(curl);

    std::error_code ec;

    auto downloadedSize =
        std::filesystem::file_size(outputPath, ec);

    if (ec || downloadedSize == 0) {

        std::filesystem::remove(outputPath, ec);

        return false;
    }

    return true;
}

// =========================================================
// BATCH THUMBNAILS
// =========================================================

std::string JobProcessor::handleThumbnailBatch(
    const std::string& jobJson
) {

    std::string downloadedInput;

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

        // -------------------------------------------------
        // CREATE OUTPUT DIRECTORY
        // -------------------------------------------------

        std::error_code ec;

        std::filesystem::create_directories(
            outputDir,
            ec
        );

        if (ec) {

            json result = {
                {"success", false},
                {"error", "failed to create output directory"}
            };

            return result.dump();
        }

        // -------------------------------------------------
        // DOWNLOAD REMOTE VIDEO OR USE LOCAL FILE
        // -------------------------------------------------

        if (isRemoteUrl(input)) {

            auto timestamp =
                std::chrono::steady_clock::now()
                    .time_since_epoch()
                    .count();

            downloadedInput =
                (
                    std::filesystem::path(outputDir) /
                    (
                        "reel_" +
                        std::to_string(reelId) +
                        "_source_" +
                        std::to_string(timestamp) +
                        ".mp4"
                    )
                ).string();

            bool downloaded = downloadFile(
                input,
                downloadedInput
            );

            if (!downloaded) {

                json result = {
                    {"success", false},
                    {"type", "thumbnail_batch"},
                    {"reelId", reelId},
                    {"error", "remote video download failed"}
                };

                return result.dump();
            }

            input = downloadedInput;
        }

        if (!fileExists(input)) {

            if (!downloadedInput.empty()) {
                std::filesystem::remove(
                    downloadedInput,
                    ec
                );
            }

            return R"({"success":false,"error":"input file not found"})";
        }

        // -------------------------------------------------
        // THUMBNAIL TIMESTAMPS
        // -------------------------------------------------

        // Generate exactly one thumbnail per Reel.
        // Capture at 1 second; the existing result contract remains unchanged.
        const std::vector<double> timestamps = {
            1.0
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
                (
                    std::filesystem::path(outputDir) /
                    filename.str()
                ).string();

            std::ostringstream timestamp;

            timestamp
                << std::fixed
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

            bool ok =
                executeFFmpeg(cmd) &&
                fileExists(output);

if (ok) {

    json uploadResult;

    bool uploaded = uploadToUploadThing(
        output,
        "image/jpeg",
        uploadResult
    );

    if (uploaded) {

        results.push_back({
            {"index", i},
            {"timestamp", timestamps[i]},
            {"path", output},
            {"url", uploadResult.value("url", "")},
            {"fileKey", uploadResult.value("fileKey", "")}
        });

    } else {

        failures.push_back({
            {"index", i},
            {"timestamp", timestamps[i]},
            {"error", "thumbnail upload failed"},
            {"uploadError", uploadResult.value("error", "unknown error")}
        });

    }

} else {

    failures.push_back({
        {"index", i},
        {"timestamp", timestamps[i]},
        {"error", "thumbnail generation failed"}
    });

}

        }

        // -------------------------------------------------
        // CLEANUP DOWNLOADED SOURCE
        // -------------------------------------------------

        if (!downloadedInput.empty()) {

            std::filesystem::remove(
                downloadedInput,
                ec
            );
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

        std::error_code ec;

        if (!downloadedInput.empty()) {
            std::filesystem::remove(
                downloadedInput,
                ec
            );
        }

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
    std::string downloadedInput;

    int reelId = 0;

    try {
        auto job = json::parse(jobJson);

        reelId = job.value("reelId", 0);

        std::string input = job.value("inputPath", "");
        std::string output = job.value("outputPath", "");

        json result = {
            {"success", false},
            {"type", "transcode"},
            {"reelId", reelId}
        };

        if (reelId <= 0) {
            result["error"] = "invalid reelId";
            return result.dump();
        }

        if (input.empty() || output.empty()) {
            result["error"] = "missing paths";
            return result.dump();
        }

        std::error_code ec;

        if (isRemoteUrl(input)) {
            auto timestamp =
                std::chrono::steady_clock::now()
                    .time_since_epoch()
                    .count();

            downloadedInput =
                output + ".source_" +
                std::to_string(timestamp) + ".mp4";

            if (!downloadFile(input, downloadedInput)) {
                result["error"] = "remote video download failed";
                return result.dump();
            }

            input = downloadedInput;
        }

        std::filesystem::path outputPath(output);
        auto parent = outputPath.parent_path();

        if (!parent.empty()) {
            std::filesystem::create_directories(parent, ec);

            if (ec) {
                result["error"] = "failed to create output directory";
                return result.dump();
            }
        }

        std::string cmd =
            "ffmpeg -hide_banner -loglevel error -y -i " +
            shellEscape(input) +
            " -c:v libx264 -preset fast -crf 23 "
            "-c:a aac " +
            shellEscape(output);

        bool transcoded =
            executeFFmpeg(cmd) &&
            fileExists(output);

        if (!downloadedInput.empty()) {
            std::filesystem::remove(downloadedInput, ec);
            downloadedInput.clear();
        }

        result["outputPath"] = output;

        if (!transcoded) {
            result["error"] = "video transcoding failed";
            return result.dump();
        }

        json uploadResult;

        bool uploaded = uploadToUploadThing(
            output,
            "video/mp4",
            uploadResult
        );

        if (uploaded) {
            result["success"] = true;
            result["url"] = uploadResult.value("url", "");
            result["fileKey"] = uploadResult.value("fileKey", "");
        } else {
            result["error"] = "video upload failed";
            result["uploadError"] =
                uploadResult.value("error", "unknown error");
        }

        return result.dump();

    } catch (const std::exception& e) {
        std::error_code ec;

        if (!downloadedInput.empty()) {
            std::filesystem::remove(downloadedInput, ec);
        }

        json result = {
            {"success", false},
            {"type", "transcode"},
            {"reelId", reelId},
            {"error", e.what()}
        };

        return result.dump();
    }
}


std::string JobProcessor::handleWatermarkDownload(
    const std::string& jobJson
) {
    int reelId = 0;
    int downloadId = 0;

    std::string sourcePath;
    std::string outputPath;
    std::string watermarkPath;

    auto cleanup = [&]() {
        std::error_code ec;

        if (!sourcePath.empty()) {
            std::filesystem::remove(sourcePath, ec);
        }

        if (!watermarkPath.empty()) {
            std::filesystem::remove(watermarkPath, ec);
        }

        if (!outputPath.empty()) {
            std::filesystem::remove(outputPath, ec);
        }
    };

    try {
        auto job = json::parse(jobJson);

        reelId = job.value("reelId", 0);
        downloadId = job.value("downloadId", 0);

        std::string input = job.value("inputPath", "");
        outputPath = job.value("outputPath", "");
        std::string username = job.value("username", "");

        if (reelId <= 0 || downloadId <= 0 ||
            input.empty() || outputPath.empty() ||
            username.empty()) {
            return json{
                {"success", false},
                {"type", "watermark_download"},
                {"reelId", reelId},
                {"downloadId", downloadId},
                {"error", "invalid watermark download job"}
            }.dump();
        }

        if (!isRemoteUrl(input)) {
            return json{
                {"success", false},
                {"type", "watermark_download"},
                {"reelId", reelId},
                {"downloadId", downloadId},
                {"error", "invalid source URL"}
            }.dump();
        }

        std::filesystem::path output(outputPath);
        std::error_code ec;

        std::filesystem::create_directories(
            output.parent_path(),
            ec
        );

        if (ec) {
            throw std::runtime_error(
                "failed to create output directory"
            );
        }

        sourcePath = outputPath + ".source.mp4";
        watermarkPath = outputPath + ".watermark.txt";

        if (!downloadFile(input, sourcePath)) {
            throw std::runtime_error(
                "source video download failed"
            );
        }

        {
            std::ofstream watermarkFile(
                watermarkPath,
                std::ios::binary | std::ios::trunc
            );

            if (!watermarkFile) {
                throw std::runtime_error(
                    "failed to create watermark text file"
                );
            }

            watermarkFile << username;

            if (!watermarkFile.good()) {
                throw std::runtime_error(
                    "failed to write watermark text"
                );
            }
        }

        std::string filter =
            "drawtext=textfile=" + watermarkPath +
            ":fontcolor=white"
            ":fontsize=24"
            ":box=1"
            ":boxcolor=black@0.35"
            ":boxborderw=8"
            ":x=w-tw-24"
            ":y=h-th-24";

        std::string cmd =
            "ffmpeg -hide_banner -loglevel error -y"
            " -i " + shellEscape(sourcePath) +
            " -vf " + shellEscape(filter) +
            " -c:v libx264"
            " -preset fast"
            " -crf 23"
            " -c:a aac"
            " -movflags +faststart " +
            shellEscape(outputPath);

        bool processed =
            executeFFmpeg(cmd) &&
            fileExists(outputPath);

        if (!processed) {
            throw std::runtime_error(
                "username watermark processing failed"
            );
        }

        json uploadResult;

        bool uploaded = uploadToUploadThing(
            outputPath,
            "video/mp4",
            uploadResult
        );

        if (!uploaded) {
            throw std::runtime_error(
                uploadResult.value(
                    "error",
                    "watermarked video upload failed"
                )
            );
        }

        json result = {
            {"success", true},
            {"type", "watermark_download"},
            {"reelId", reelId},
            {"downloadId", downloadId},
            {"url", uploadResult.value("url", "")},
            {"fileKey", uploadResult.value("fileKey", "")}
        };

        cleanup();
        return result.dump();

    } catch (const std::exception& e) {
        cleanup();

        return json{
            {"success", false},
            {"type", "watermark_download"},
            {"reelId", reelId},
            {"downloadId", downloadId},
            {"error", e.what()}
        }.dump();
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