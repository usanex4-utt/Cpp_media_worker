#pragma once

#include <string>

// Each function returns true only if ffmpeg produced a non-empty output file.
bool extractFrame(
    const std::string& input,
    const std::string& seconds,
    const std::string& output
);

bool transcodeToMp4(const std::string& input, const std::string& output);

// Burns the text stored in textFile into the bottom-right corner.
bool addWatermark(
    const std::string& input,
    const std::string& textFile,
    const std::string& output
);
