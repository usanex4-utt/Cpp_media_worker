#include "job_processor.hpp"
#include "logger.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <cstdio>
#include <cstdlib>

using nlohmann::json;

static std::string runCommand(const std::string& cmd) {
    std::array<char, 4096> buf{};
    std::string out;
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) return out;
    while (fgets(buf.data(), buf.size(), pipe)) {
        out += buf.data();
    }
    pclose(pipe);
    return out;
}

std::string JobProcessor::process(const std::string& jobJson) {
    json job;
    try {
        job = json::parse(jobJson);
    } catch (...) {
        return R"({"success":false,"error":"invalid json"})";
    }

    std::string type = job.value("type", "");
    if (type == "thumbnail") return handleThumbnail(jobJson);
    if (type == "transcode") return handleTranscode(jobJson);
    if (type == "scoring")   return handleScoring(jobJson);

    return R"({"success":false,"error":"unknown job type"})";
}

std::string JobProcessor::handleThumbnail(const std::string& jobJson) {
    auto job = json::parse(jobJson);
    std::string input = job.value("inputPath", "");
    std::string output = job.value("outputPath", "");
    if (input.empty() || output.empty()) {
        return R"({"success":false,"error":"missing paths"})";
    }

    std::string cmd =
        "ffmpeg -y -ss 00:00:01 -i \"" + input +
        "\" -frames:v 1 -q:v 2 \"" + output + "\" 2>/dev/null";
    runCommand(cmd);

    bool ok = false;
    std::FILE* f = std::fopen(output.c_str(), "rb");
    if (f) {
        ok = true;
        std::fclose(f);
    }

    json out = {{"success", ok}, {"outputPath", output}, {"type", "thumbnail"}};
    return out.dump();
}

std::string JobProcessor::handleTranscode(const std::string& jobJson) {
    auto job = json::parse(jobJson);
    std::string input = job.value("inputPath", "");
    std::string output = job.value("outputPath", "");
    if (input.empty() || output.empty()) {
        return R"({"success":false,"error":"missing paths"})";
    }

    std::string cmd =
        "ffmpeg -y -i \"" + input +
        "\" -c:v libx264 -preset fast -crf 23 -c:a aac \"" + output + "\" 2>/dev/null";
    runCommand(cmd);

    bool ok = false;
    std::FILE* f = std::fopen(output.c_str(), "rb");
    if (f) {
        ok = true;
        std::fclose(f);
    }

    json out = {{"success", ok}, {"outputPath", output}, {"type", "transcode"}};
    return out.dump();
}

std::string JobProcessor::handleScoring(const std::string& jobJson) {
    auto job = json::parse(jobJson);
    int reelId = job.value("reelId", 0);

    double score = 0.5;
    json out = {
        {"success", true},
        {"type", "scoring"},
        {"reelId", reelId},
        {"score", score}
    };
    return out.dump();
}