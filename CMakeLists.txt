cmake_minimum_required(VERSION 3.20)

project(usanex_media_worker LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type")

find_package(PkgConfig REQUIRED)
pkg_check_modules(HIREDIS REQUIRED IMPORTED_TARGET hiredis)
pkg_check_modules(LIBCURL REQUIRED IMPORTED_TARGET libcurl)
find_package(OpenSSL REQUIRED)
find_package(nlohmann_json REQUIRED)
find_library(HIREDIS_SSL_LIBRARY NAMES hiredis_ssl REQUIRED)

add_executable(media_worker
    src/main.cpp
    src/http/feed_handler.cpp
    src/http/http_response.cpp
    src/http/http_server.cpp
    src/jobs/job_processor.cpp
    src/jobs/thumbnail_batch_job.cpp
    src/jobs/thumbnail_job.cpp
    src/jobs/transcode_job.cpp
    src/jobs/watermark_job.cpp
    src/media/ffmpeg.cpp
    src/net/http_client.cpp
    src/net/uploadthing.cpp
    src/net/uploadthing_config.cpp
    src/redis/redis_commands.cpp
    src/redis/redis_connection.cpp
    src/redis/redis_url.cpp
    src/worker/media_worker.cpp
)

target_include_directories(media_worker PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_link_libraries(media_worker PRIVATE
    PkgConfig::HIREDIS
    ${HIREDIS_SSL_LIBRARY}
    OpenSSL::SSL
    OpenSSL::Crypto
    nlohmann_json::nlohmann_json
    PkgConfig::LIBCURL
)

target_compile_options(media_worker PRIVATE -Wall -Wextra -Wpedantic)

install(TARGETS media_worker RUNTIME DESTINATION bin)
