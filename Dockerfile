
# =========================================================
# STAGE 1: BUILD
# =========================================================

FROM ubuntu:24.04 AS build

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        build-essential \
        cmake \
        pkg-config \
        libhiredis-dev \
        libssl-dev \
        libcurl4-openssl-dev \
        nlohmann-json3-dev \
        ca-certificates \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src

COPY . .
RUN rm -rf build

# Configure
RUN cmake -S . -B build \
    -DCMAKE_BUILD_TYPE=Release

# Compile
RUN cmake --build build --parallel 2

# Verify executable
RUN test -x /src/build/media_worker

# Check dynamic libraries
RUN ldd /src/build/media_worker


# =========================================================
# STAGE 2: RUNTIME
# =========================================================

FROM ubuntu:24.04 AS runtime

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        ffmpeg \
        libhiredis1.1.0 \
        libssl3 \
        libcurl4 \
        ca-certificates \
    && rm -rf /var/lib/apt/lists/*

# Application directory
WORKDIR /app

# Copy compiled binary
COPY --from=build /src/build/media_worker \
    /usr/local/bin/media_worker

# Check runtime libraries
RUN ldd /usr/local/bin/media_worker \
    && ! ldd /usr/local/bin/media_worker | grep -q "not found"

# Run worker
CMD ["/usr/local/bin/media_worker"]
