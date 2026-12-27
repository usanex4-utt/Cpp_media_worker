#include "media/ffmpeg.hpp"
#include "core/files.hpp"

#include <sys/wait.h>

#include <cstdlib>

namespace {

// Quotes a value so the shell treats it as a single literal argument.
std::string shellEscape(const std::string& value) {
    std::string escaped = "'";

    for (const char c : value) {
        if (c == '\'') {
            escaped += "'\\''";
        } else {
            escaped += c;
        }
    }

    return escaped + "'";
}

bool run(const std::string& arguments, const std::string& output) {
    const std::string command =
        "ffmpeg -hide_banner -loglevel error -y " + arguments + " " +
        shellEscape(output);

    const int status = std::system(command.c_str());

    return status != -1 && WIFEXITED(status) && WEXITSTATUS(status) == 0 &&
           fileExists(output);
}

} // namespace

bool extractFrame(
    const std::string& input,
    const std::string& seconds,
    const std::string& output
) {
    return run(
        "-ss " + seconds + " -i " + shellEscape(input) +
        " -frames:v 1 -q:v 2", output);
}

bool transcodeToMp4(const std::string& input, const std::string& output) {
    return run(
        "-i " + shellEscape(input) +
        " -c:v libx264 -preset fast -crf 23 -c:a aac", output);
}

bool addWatermark(
    const std::string& input,
    const std::string& textFile,
    const std::string& output
) {
    const std::string filter =
        "drawtext=textfile=" + textFile +
        ":fontcolor=white:fontsize=24:box=1:boxcolor=black@0.35"
        ":boxborderw=8:x=w-tw-24:y=h-th-24";

    return run(
        "-i " + shellEscape(input) + " -vf " + shellEscape(filter) +
        " -c:v libx264 -preset fast -crf 23 -c:a aac -movflags +faststart",
        output);
}
