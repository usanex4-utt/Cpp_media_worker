# USANEX Media Worker

C++20 service that processes media jobs from Redis and serves cached feeds.

## Environment
| Variable | Required | Purpose |
|---|---|---|
| `REDIS_CLOUD_URL` | yes | `redis://` or `rediss://` URL |
| `UPLOADTHING_TOKEN` | for uploads | base64 JSON with `appId`, `apiKey` |
| `PORT` | no | HTTP port (default 10000) |

## Jobs (`usanex:jobs:media`)
`thumbnail`, `thumbnail_batch`, `transcode`, `watermark_download`, `scoring`.
Results are pushed to `usanex:jobs:media:results`.

## HTTP
`GET /health`, `GET /feed/<surface>/<ident>`

## Run
    docker build -t media-worker .
    docker run -e REDIS_CLOUD_URL=... -p 10000:10000 media-worker

## Layout
`src/core` logging and files, `src/redis` client, `src/http` server and feed,
`src/net` downloads and uploads, `src/media` ffmpeg, `src/jobs` job handlers,
`src/worker` queue loop.
