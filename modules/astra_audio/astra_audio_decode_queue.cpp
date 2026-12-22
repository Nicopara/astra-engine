#include "astra_audio_decode_queue.h"

#include "servers/audio/audio_server.h"

String AstraAudioDecodeQueue::stream_key(const Ref<AudioStream> &p_stream) {
	if (p_stream.is_null()) {
		return String();
	}
	const String path = p_stream->get_path();
	if (!path.is_empty() && !path.contains("::")) {
		return path;
	}
	// Built-in (sub-resource) or unsaved streams: their path isn't unique to their data.
	return "#" + itos((int64_t)(uint64_t)p_stream->get_instance_id());
}

int AstraAudioDecodeQueue::current_mix_rate() {
	double mix_rate = AudioServer::get_singleton() ? AudioServer::get_singleton()->get_mix_rate() : 48000.0;
	return mix_rate > 0.0 ? (int)mix_rate : 48000;
}

bool AstraAudioDecodeQueue::decode_pcm16(const Ref<AudioStream> &p_stream, int p_mix_rate, LocalVector<int16_t> &r_pcm) {
	r_pcm.clear();
	if (p_stream.is_null()) {
		return false;
	}
	Ref<AudioStreamPlayback> playback = p_stream->instantiate_playback();
	if (playback.is_null()) {
		return false;
	}
	const int chunk_frames = 8192;
	const double length_sec = p_stream->get_length();
	const int64_t max_frames = length_sec > 0.0
			? (int64_t)(length_sec * p_mix_rate) + chunk_frames
			: (int64_t)p_mix_rate * 60;
	if (length_sec > 0.0) {
		r_pcm.reserve((uint32_t)MIN<int64_t>(max_frames * 2, INT32_MAX));
	}

	LocalVector<AudioFrame> mix_buf;
	mix_buf.resize(chunk_frames);
	playback->start(0.0);
	int64_t pulled = 0;
	while (pulled < max_frames) {
		const int mixed = playback->mix(mix_buf.ptr(), 1.0f, chunk_frames);
		if (mixed <= 0) {
			break;
		}
		const uint32_t old_size = r_pcm.size();
		r_pcm.resize(old_size + (uint32_t)mixed * 2);
		for (int i = 0; i < mixed; i++) {
			r_pcm[old_size + i * 2] = (int16_t)(CLAMP(mix_buf[i].left, -1.0f, 1.0f) * 32767.0f);
			r_pcm[old_size + i * 2 + 1] = (int16_t)(CLAMP(mix_buf[i].right, -1.0f, 1.0f) * 32767.0f);
		}
		pulled += mixed;
		if (mixed < chunk_frames) {
			break;
		}
	}
	playback->stop();
	return !r_pcm.is_empty();
}

void AstraAudioDecodeQueue::_run(void *p_job) {
	Job *job = static_cast<Job *>(p_job);
	decode_pcm16(job->stream, job->mix_rate, job->pcm);
	job->done.store(true, std::memory_order_release);
}

void AstraAudioDecodeQueue::request(const String &p_key, const Ref<AudioStream> &p_stream, int p_mix_rate) {
	if (p_key.is_empty() || p_stream.is_null() || jobs.has(p_key)) {
		return;
	}
	Job *job = memnew(Job);
	job->stream = p_stream;
	job->mix_rate = p_mix_rate;
	jobs.insert(p_key, job);
	job->task = WorkerThreadPool::get_singleton()->add_native_task(&AstraAudioDecodeQueue::_run, job, false, "AstraAudio decode");
}

void AstraAudioDecodeQueue::take_finished(LocalVector<Result> &r_finished) {
	LocalVector<String> finished_keys;
	for (const KeyValue<String, Job *> &kv : jobs) {
		if (kv.value->done.load(std::memory_order_acquire)) {
			finished_keys.push_back(kv.key);
		}
	}
	for (const String &key : finished_keys) {
		Job *job = jobs[key];
		// Done already: this returns at once and releases the task.
		WorkerThreadPool::get_singleton()->wait_for_task_completion(job->task);
		Result r;
		r.key = key;
		r.pcm = std::move(job->pcm);
		r.mix_rate = job->mix_rate;
		r_finished.push_back(std::move(r));
		jobs.erase(key);
		memdelete(job);
	}
}

void AstraAudioDecodeQueue::wait_all() {
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	for (const KeyValue<String, Job *> &kv : jobs) {
		if (pool) {
			pool->wait_for_task_completion(kv.value->task);
		}
		memdelete(kv.value);
	}
	jobs.clear();
}
