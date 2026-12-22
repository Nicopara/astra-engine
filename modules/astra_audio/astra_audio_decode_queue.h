#pragma once

#include "core/object/worker_thread_pool.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "scene/resources/audio/audio_stream.h"

#include <atomic>
#include <cstdint>

// Decodes AudioStreams to 16-bit stereo PCM on the WorkerThreadPool, so the first play of a sound never decodes on
// the calling thread or under the audio server's lock. Not thread-safe itself: the owner calls it under its own
// lock. Only the decode runs on the worker, on a playback instance of its own.
class AstraAudioDecodeQueue {
public:
	struct Result {
		String key;
		LocalVector<int16_t> pcm; // Interleaved stereo.
		int mix_rate = 0;
	};

	// The cache key of a stream: its resource path when it has one (a stream freed and loaded again finds its
	// buffer), else its instance id.
	static String stream_key(const Ref<AudioStream> &p_stream);
	static int current_mix_rate();
	// The decode itself, on the calling thread. Generator streams (length 0) give 60 s.
	static bool decode_pcm16(const Ref<AudioStream> &p_stream, int p_mix_rate, LocalVector<int16_t> &r_pcm);

	// Starts a decode of p_stream under p_key unless one is already running. Returns at once.
	void request(const String &p_key, const Ref<AudioStream> &p_stream, int p_mix_rate);
	bool is_pending(const String &p_key) const { return jobs.has(p_key); }
	int get_pending_count() const { return (int)jobs.size(); }
	// Moves out the decodes that have finished since the last call. Never waits for a running one.
	void take_finished(LocalVector<Result> &r_finished);
	// Waits for every running decode and drops the results (shutdown).
	void wait_all();

	~AstraAudioDecodeQueue() { wait_all(); }

private:
	struct Job {
		Ref<AudioStream> stream;
		int mix_rate = 0;
		LocalVector<int16_t> pcm;
		std::atomic<bool> done{ false };
		WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
	};

	static void _run(void *p_job);

	HashMap<String, Job *> jobs;
};
