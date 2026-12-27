#pragma once

#include <string>

// Writes a JSON response. Set cors for browser-facing feed endpoints.
void sendJson(int client, int status, const std::string& body, bool cors = false);

// Answers a CORS preflight request.
void sendPreflight(int client);
