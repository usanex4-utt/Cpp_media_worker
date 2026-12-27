#include "net/uploadthing.hpp"
#include "net/uploadthing_config.hpp"
#include "net/http_client.hpp"
#include "core/files.hpp"
#include "core/logger.hpp"

#include <cstdint>
#include <filesystem>

using nlohmann::json;

namespace {

struct FileInfo {
    std::string path;
    std::string name;
    std::string mimeType;
    std::uintmax_t size;
};

struct UploadTarget {
    std::string url;
    std::string key;
};

// Step 1: request a signed upload URL.
bool prepareUpload(
    const FileInfo& file,
    const std::string& apiKey,
    UploadTarget& target
) {
    const CurlHandle curl = makeCurl();
    if (!curl) return false;

    const std::string payload = json{
        {"fileName", file.name},
        {"fileSize", file.size},
        {"fileType", file.mimeType}
    }.dump();

    const std::string authHeader = "x-uploadthing-api-key: " + apiKey;
    curl_slist* list = curl_slist_append(
        nullptr, "Content-Type: application/json");
    list = curl_slist_append(list, authHeader.c_str());
    const std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(
        list, &curl_slist_free_all);

    CURL* handle = curl.get();
    curl_easy_setopt(
        handle, CURLOPT_URL, "https://api.uploadthing.com/v7/prepareUpload");
    curl_easy_setopt(handle, CURLOPT_HTTPHEADER, headers.get());
    curl_easy_setopt(handle, CURLOPT_POST, 1L);
    curl_easy_setopt(handle, CURLOPT_POSTFIELDS, payload.c_str());
    curl_easy_setopt(handle, CURLOPT_POSTFIELDSIZE,
                     static_cast<long>(payload.size()));
    setCommonOptions(handle, 20L, 60L);

    std::string response;

    if (!performForText(handle, response)) {
        Logger::error("UploadThing prepareUpload request failed");
        return false;
    }

    json prepared;

    try {
        prepared = json::parse(response);
    } catch (...) {
        Logger::error("UploadThing returned invalid prepare response");
        return false;
    }

    target.url = prepared.value("url", "");
    target.key = prepared.value("key", "");

    if (target.url.empty() || target.key.empty()) {
        Logger::error("UploadThing prepare response missing URL or key");
        return false;
    }

    return true;
}

// Step 2: send the file as a multipart PUT.
bool putFile(
    const FileInfo& file,
    const std::string& uploadUrl,
    std::string& response
) {
    const CurlHandle curl = makeCurl();
    if (!curl) return false;

    const std::unique_ptr<curl_mime, decltype(&curl_mime_free)> mime(
        curl_mime_init(curl.get()), &curl_mime_free);
    if (!mime) return false;

    curl_mimepart* part = curl_mime_addpart(mime.get());
    curl_mime_name(part, "file");
    curl_mime_filedata(part, file.path.c_str());
    curl_mime_filename(part, file.name.c_str());
    curl_mime_type(part, file.mimeType.c_str());

    CURL* handle = curl.get();
    curl_easy_setopt(handle, CURLOPT_URL, uploadUrl.c_str());
    curl_easy_setopt(handle, CURLOPT_MIMEPOST, mime.get());
    curl_easy_setopt(handle, CURLOPT_CUSTOMREQUEST, "PUT");
    setCommonOptions(handle, 30L, 900L);

    if (!performForText(handle, response)) {
        Logger::error("UploadThing file upload failed");
        return false;
    }

    return true;
}

// Step 3: prefer the URL returned by the server over the derived one.
std::string publicUrl(const std::string& response, const std::string& fallback) {
    const json uploaded = json::parse(response, nullptr, false);

    if (uploaded.is_object()) {
        for (const char* field : {"ufsUrl", "url"}) {
            if (uploaded.contains(field) && uploaded[field].is_string()) {
                return uploaded[field].get<std::string>();
            }
        }
    }

    return fallback;
}

} // namespace

bool uploadToUploadThing(
    const std::string& filePath,
    const std::string& mimeType,
    json& result
) {
    if (!fileExists(filePath)) return false;

    UploadThingConfig config;

    if (!loadUploadThingConfig(config)) {
        Logger::error("UploadThing configuration is missing or invalid");
        return false;
    }

    std::error_code ec;
    const FileInfo file{
        filePath,
        std::filesystem::path(filePath).filename().string(),
        mimeType,
        std::filesystem::file_size(filePath, ec)
    };

    if (ec || file.size == 0) return false;

    UploadTarget target;
    std::string response;

    if (!prepareUpload(file, config.apiKey, target) ||
        !putFile(file, target.url, response)) {
        return false;
    }

    const std::string fallback =
        "https://" + config.appId + ".ufs.sh/f/" + target.key;

    result = {
        {"success", true},
        {"url", publicUrl(response, fallback)},
        {"fileKey", target.key},
        {"fileName", file.name},
        {"fileSize", file.size},
        {"mimeType", file.mimeType}
    };

    return true;
}
