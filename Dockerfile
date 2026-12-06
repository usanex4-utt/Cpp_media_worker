# ---- Stage 1: Build ----
FROM ubuntu:24.04 AS build

# apt-get update ko retry logic ke saath chalayein
RUN for i in 1 2 3; do \
        apt-get update && break || sleep 5; \
    done \
    && apt-get install -y \
        build-essential \
        cmake \
        pkg-config \
        libhiredis-dev \
        nlohmann-json3-dev \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY . .

# Build karein (CMakeLists.txt mein hiredis_ssl link hona chahiye)
RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
    && cmake --build build -j

# ---- Stage 2: Runtime ----
FROM ubuntu:24.04

# Runtime dependencies install karein (galat package hata diya)
RUN for i in 1 2 3; do \
        apt-get update && break || sleep 5; \
    done \
    && apt-get install -y \
        ffmpeg \
        libhiredis1.1.0 \
        libssl3 \
    && rm -rf /var/lib/apt/lists/*

COPY --from=build /src/build/media_worker /usr/local/bin/media_worker

CMD ["/usr/local/bin/media_worker"]
