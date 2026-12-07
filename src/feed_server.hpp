#pragma once

#include <string>

// Handles feed requests on the existing Render HTTP connection.
// Returns true if the request was handled.
bool handleFeedRequest(
    int client,
    const std::string& redisUrl,
    const char* request,
    int requestLength
);