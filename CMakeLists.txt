
cmake_minimum_required(VERSION 3.20)

project(usanex_media_worker LANGUAGES CXX)

# =========================================================
# C++ CONFIGURATION
# =========================================================

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type")

# =========================================================
# DEPENDENCIES
# =========================================================

find_package(PkgConfig REQUIRED)

# Hiredis
pkg_check_modules(HIREDIS REQUIRED IMPORTED_TARGET hiredis)

# libcurl - HTTP/HTTPS downloads
pkg_check_modules(LIBCURL REQUIRED IMPORTED_TARGET libcurl)

# OpenSSL
find_package(OpenSSL REQUIRED)

# JSON
find_package(nlohmann_json REQUIRED)

# Hiredis SSL library
find_library(HIREDIS_SSL_LIBRARY
    NAMES hiredis_ssl
    REQUIRED
)

# =========================================================
# EXECUTABLE
# =========================================================

add_executable(media_worker
    src/main.cpp
    src/redis_client.cpp
    src/job_processor.cpp
    src/feed_server.cpp
)

# =========================================================
# INCLUDE DIRECTORIES
# =========================================================

target_include_directories(media_worker PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# =========================================================
# LINK LIBRARIES
# =========================================================

target_link_libraries(media_worker PRIVATE
    PkgConfig::HIREDIS
    ${HIREDIS_SSL_LIBRARY}
    OpenSSL::SSL
    OpenSSL::Crypto
    nlohmann_json::nlohmann_json
    PkgConfig::LIBCURL
)

# =========================================================
# COMPILER WARNINGS
# =========================================================

target_compile_options(media_worker PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

# =========================================================
# INSTALL
# =========================================================

install(
    TARGETS media_worker
    RUNTIME DESTINATION bin
)

message(STATUS "======================================")
message(STATUS "USANEX MEDIA WORKER CONFIGURATION")
message(STATUS "C++ Standard: ${CMAKE_CXX_STANDARD}")
message(STATUS "OpenSSL: ${OPENSSL_VERSION}")
message(STATUS "Hiredis SSL: ${HIREDIS_SSL_LIBRARY}")
message(STATUS "======================================")
