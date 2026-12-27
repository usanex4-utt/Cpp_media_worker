#pragma once

#include <curl/curl.h>

#include <memory>
#include <string>

using CurlHandle = std::unique_ptr<CURL, decltype(&curl_easy_cleanup)>;

// Returns a new handle, or an empty one if libcurl could not be initialised.
CurlHandle makeCurl();

// Applies timeouts and TLS verification shared by all requests.
void setCommonOptions(CURL* curl, long connectTimeout, long timeout);

// Performs the request, collecting the body. True only for HTTP 2xx.
bool performForText(CURL* curl, std::string& response);

bool isRemoteUrl(const std::string& value);

// Downloads an HTTP/HTTPS resource to a local file.
bool downloadFile(const std::string& url, const std::string& outputPath);
