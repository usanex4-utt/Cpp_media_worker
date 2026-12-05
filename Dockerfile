FROM ubuntu:24.04 AS build
RUN apt-get update && apt-get install -y \
    build-essential cmake pkg-config \
    libhiredis-dev libhiredis-openssl-dev \
    nlohmann-json3-dev \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY . .
RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && \
    cmake --build build -j

FROM ubuntu:24.04
RUN apt-get update && apt-get install -y \
    ffmpeg \
    libhiredis1.1.0 \
    libhiredis-openssl1.1.0 \
    libssl3 \
    && rm -rf /var/lib/apt/lists/*
COPY --from=build /src/build/media_worker /usr/local/bin/media_worker
CMD ["/usr/local/bin/media_worker"]