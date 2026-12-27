#pragma once

#include <nlohmann/json.hpp>

#include <string>

std::string handleThumbnail(const nlohmann::json& job);
std::string handleThumbnailBatch(const nlohmann::json& job);
std::string handleTranscode(const nlohmann::json& job);
std::string handleWatermarkDownload(const nlohmann::json& job);
std::string handleScoring(const nlohmann::json& job);

// Unique suffix for temporary source files.
std::string timestampSuffix();

// Creates the parent directory of a file path, if it has one.
bool ensureParentDirectory(const std::string& filePath);
