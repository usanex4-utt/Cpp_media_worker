cmake_minimum_required(VERSION 3.20)
project(usanex_media_worker CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# =========================================================
# hiredis — pkg-config se
# =========================================================
find_package(PkgConfig REQUIRED)
pkg_check_modules(HIREDIS REQUIRED hiredis)

# =========================================================
# nlohmann_json — CMake package se (Ubuntu/Debian default)
# =========================================================
find_package(nlohmann_json REQUIRED)

# =========================================================
# Executable
# =========================================================
add_executable(media_worker
  src/main.cpp
  src/redis_client.cpp
  src/job_processor.cpp
)

target_include_directories(media_worker PRIVATE
  ${HIREDIS_INCLUDE_DIRS}
  src
)

target_link_libraries(media_worker PRIVATE
  ${HIREDIS_LIBRARIES}
  nlohmann_json::nlohmann_json
)

target_compile_options(media_worker PRIVATE -Wall -Wextra -O2)
target_link_libraries(media_worker PRIVATE
  ${HIREDIS_LIBRARIES}
  hiredis_ssl
  nlohmann_json::nlohmann_json
)