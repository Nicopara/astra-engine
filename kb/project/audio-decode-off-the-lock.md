---
type: Finding
title: astra_audio decodes streams on a worker, never under the server lock
description: The first play of a stream decoded it whole on the calling thread while holding AstraAudioServer::lock. Now AstraAudioDecodeQueue decodes on the WorkerThreadPool; the play starts from step() when it is done, and prewarm_stream() decodes at load time.
tags: [audio, threading, performance]
status: stable
sources:
  - id: review
    title: Engine review, 2026-12-22, finding AU-1.
  - id: test
    title: "[Audio][AstraAudio] decode queue cases, Linux editor build with tests=yes, 2026-12-22."
generated: { by: claude_code/claude-opus-5-5, at: 2026-12-22T00:00:00Z }
---

# astra_audio decodes streams on a worker, never under the server lock

## Before

`OpenALBackend::get_or_create_stream_buffer` mixed the whole stream to 16-bit
PCM (60 s for generator streams) on the caller of `play_one_shot` or
`set_voice_stream`, inside `MutexLock guard(lock)`. `step()` and every other
audio call waited meanwhile. The cache was keyed by instance id, so a stream
loaded again decoded again and leaked the old buffer.[^review]

## Now

- `AstraAudioDecodeQueue` runs the decode as a `WorkerThreadPool` native task
  on a playback instance of its own; the server polls it in `step()` under the
  lock and only uploads the finished PCM (`alBufferData`).
- First `play_one_shot` of an undecoded stream returns `true` and the sound
  starts when the decode finishes; it is dropped if that took over 0.5 s, and
  at most 4 wait per stream. A voice keeps its pending stream and plays when it
  is ready; `is_voice_playing` is true meanwhile (the game re-calls
  `PlayVoice` on looping voices that report not playing).
- `prewarm_stream(stream)` starts the decode ahead of time;
  `is_stream_ready`, `get_pending_decode_count` report.
- Buffers are keyed by resource path (instance id for built-in streams).
- A stream that fails to decode is remembered and not retried.

## Evidence

A 60 s 44.1 kHz stereo WAV: the direct decode took 18.1 ms on the calling
thread; the queued request returned in 26 us and the worker's PCM is identical
byte for byte.[^test] WAV is the cheapest format; Ogg Vorbis costs more per
second, so the old stall was larger for music. The server path itself (OpenAL
plus vaudio) was not run: the Linux test machine has OpenAL but no vaudio
library, so the server never initializes there.

## Left

`alBufferData` still copies the finished PCM on the main thread in `step()`
(about 10 MB per minute of stereo). Streaming long music through queued AL
buffers would remove it.
