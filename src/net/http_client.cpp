#include "net/http_client.hpp"
#include "core/files.hpp"
#include "core/logger.hpp"

#include <fstream>

namespace {

size_t writeToFile(char* data, size_t size, size_t count, void* target) {
    auto* file = static_cast<std::ofstream*>(target);
    const size_t bytes = size * count;

    file->write(data, static_cast<std::streamsize>(bytes));
    return file->good() ? bytes : 0;
}

size_t writeToString(char* data, size_t size, size_t count, void* target) {
    const size_t bytes = size * count;
    static_cast<std::string*>(target)->append(data, bytes);
    return bytes;
}

bool isSuccess(long status) {
    return status >= 200 && status < 300;
}

} // namespace

CurlHandle makeCurl() {
    static const CURLcode init = curl_global_init(CURL_GLOBAL_DEFAULT);
    return CurlHandle(
        init == CURLE_OK ? curl_easy_init() : nullptr, &curl_easy_cleanup);
}

void setCommonOptions(CURL* curl, long connectTimeout, long timeout) {
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, connectTimeout);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeout);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
}

bool performForText(CURL* curl, std::string& response) {
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeToString);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

    const CURLcode code = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);

    return code == CURLE_OK && isSuccess(status);
}

bool isRemoteUrl(const std::string& value) {
    return value.rfind("https://", 0) == 0 || value.rfind("http://", 0) == 0;
}

bool downloadFile(const std::string& url, const std::string& outputPath) {
    if (!isRemoteUrl(url)) return false;

    const CurlHandle curl = makeCurl();
    if (!curl) return false;

    std::ofstream file(outputPath, std::ios::binary | std::ios::trunc);
    if (!file.is_open()) return false;

    CURL* handle = curl.get();
    curl_easy_setopt(handle, CURLOPT_URL, url.c_str());
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, writeToFile);
    curl_easy_setopt(handle, CURLOPT_WRITEDATA, &file);
    curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(handle, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(handle, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(handle, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(handle, CURLOPT_USERAGENT, "USANEX-MediaWorker/1.0");
    setCommonOptions(handle, 20L, 600L);

    const CURLcode code = curl_easy_perform(handle);
    long status = 0;
    curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &status);

    file.flush();
    const bool writeOk = file.good();
    file.close();

    if (code != CURLE_OK || !isSuccess(status) || !writeOk) {
        Logger::error(
            "Remote download failed. CURL=%d (%s), HTTP=%ld, writeOk=%d",
            static_cast<int>(code), curl_easy_strerror(code),
            status, writeOk ? 1 : 0);
        TempFile(outputPath).remove();
        return false;
    }

    if (!fileExists(outputPath)) {
        TempFile(outputPath).remove();
        return false;
    }

    return true;
}
