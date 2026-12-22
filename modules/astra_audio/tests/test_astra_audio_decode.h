#pragma once

#include "tests/test_macros.h"

#include "../astra_audio_decode_queue.h"

#include "core/os/os.h"
#include "core/os/time.h"
#include "scene/resources/audio/audio_stream_wav.h"

// The first play of a stream used to decode it whole on the calling thread while holding the audio server's lock.
// The decode now runs on the WorkerThreadPool; these check that a request returns before the decode is done and
// that the worker's PCM is the PCM the old synchronous path made.
namespace TestAstraAudioDecode {

static Ref<AudioStreamWAV> make_tone(double p_seconds, int p_rate = 44100) {
	const int frames = int(p_seconds * p_rate);
	Vector<uint8_t> data;
	data.resize(frames * 4);
	int16_t *w = reinterpret_cast<int16_t *>(data.ptrw());
	for (int i = 0; i < frames; i++) {
		const int16_t v = int16_t(Math::sin(i * 0.05) * 12000.0);
		w[i * 2] = v;
		w[i * 2 + 1] = int16_t(-v);
	}
	Ref<AudioStreamWAV> wav;
	wav.instantiate();
	wav->set_format(AudioStreamWAV::FORMAT_16_BITS);
	wav->set_stereo(true);
	wav->set_mix_rate(p_rate);
	wav->set_data(data);
	return wav;
}

TEST_CASE("[Audio][AstraAudio] Decode queue: a request returns before the decode, the result matches a direct decode") {
	const Ref<AudioStreamWAV> wav = make_tone(60.0);
	const int rate = AstraAudioDecodeQueue::current_mix_rate();

	LocalVector<int16_t> direct;
	const uint64_t d0 = Time::get_singleton()->get_ticks_usec();
	REQUIRE(AstraAudioDecodeQueue::decode_pcm16(wav, rate, direct));
	const uint64_t direct_us = Time::get_singleton()->get_ticks_usec() - d0;
	// 60 s of stereo at the mix rate, give or take the resampler's tail.
	CHECK(direct.size() >= uint32_t(rate * 60 * 2) - 2u * 8192u);

	AstraAudioDecodeQueue queue;
	const String key = "test://tone";
	const uint64_t r0 = Time::get_singleton()->get_ticks_usec();
	queue.request(key, wav, rate);
	const uint64_t request_us = Time::get_singleton()->get_ticks_usec() - r0;
	CHECK(queue.is_pending(key));
	// A second request for the same key starts nothing.
	queue.request(key, wav, rate);
	CHECK(queue.get_pending_count() == 1);
	MESSAGE(vformat("[AstraAudio] 60 s stream: direct decode %d us on the calling thread, queued request %d us.", (int64_t)direct_us, (int64_t)request_us));
	CHECK(request_us * 10 < direct_us);

	LocalVector<AstraAudioDecodeQueue::Result> finished;
	const uint64_t deadline = Time::get_singleton()->get_ticks_msec() + 20000;
	while (finished.is_empty() && Time::get_singleton()->get_ticks_msec() < deadline) {
		queue.take_finished(finished);
		if (finished.is_empty()) {
			OS::get_singleton()->delay_usec(1000);
		}
	}
	REQUIRE(finished.size() == 1);
	CHECK(finished[0].key == key);
	CHECK(finished[0].mix_rate == rate);
	REQUIRE(finished[0].pcm.size() == direct.size());
	CHECK(memcmp(finished[0].pcm.ptr(), direct.ptr(), direct.size() * sizeof(int16_t)) == 0);
	CHECK_FALSE(queue.is_pending(key));
}

TEST_CASE("[Audio][AstraAudio] Decode queue: keys by path, else by instance; shutdown waits for running decodes") {
	const Ref<AudioStreamWAV> wav = make_tone(1.0);
	CHECK(AstraAudioDecodeQueue::stream_key(wav).begins_with("#"));
	wav->set_path_cache("res://sounds/tone.wav");
	CHECK(AstraAudioDecodeQueue::stream_key(wav) == "res://sounds/tone.wav");
	CHECK(AstraAudioDecodeQueue::stream_key(Ref<AudioStream>()).is_empty());

	AstraAudioDecodeQueue queue;
	queue.request("a", make_tone(5.0), 48000);
	queue.request("b", make_tone(5.0), 48000);
	CHECK(queue.get_pending_count() == 2);
	queue.wait_all();
	CHECK(queue.get_pending_count() == 0);
}

} // namespace TestAstraAudioDecode
