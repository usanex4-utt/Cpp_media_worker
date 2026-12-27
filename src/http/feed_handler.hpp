#pragma once

#include <string>

// Serves a GET or OPTIONS request under /feed/ from the Redis cache.
void handleFeedRequest(
    int client,
    const std::string& redisUrl,
    const std::string& request
);
