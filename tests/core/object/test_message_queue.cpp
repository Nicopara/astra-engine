/**************************************************************************/
/*  test_message_queue.cpp                                                */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/


#include "tests/test_macros.h"

TEST_FORCE_LINK(test_message_queue)

#include "core/object/callable_mp.h"
#include "core/object/message_queue.h"
#include "core/object/ref_counted.h"

namespace TestMessageQueue {

// Floods a small CallQueue from inside one of its own flushed calls until it
// overflows. The overflow prints statistics(), which used to destroy every
// queued message: the flood messages were then destroyed a second time and
// called after being destroyed by flush().
class QueueFlooder : public Object {
public:
	CallQueue *queue = nullptr;
	Ref<RefCounted> payload;
	int pushed = 0;
	int failed = 0;
	int flood_calls = 0;
	int payload_refs_seen_bad = 0;
	String report_during_flood;

	void flood_target(const Ref<RefCounted> &p_payload) {
		flood_calls++;
		if (p_payload != payload) {
			payload_refs_seen_bad++;
		}
	}

	void start_flood() {
		// Bounded: the queue holds a few hundred of these at most.
		for (int i = 0; i < 100000 && failed < 3; i++) {
			Error err = queue->push_callable(callable_mp(this, &QueueFlooder::flood_target), payload);
			if (err == OK) {
				pushed++;
			} else {
				CHECK(err == ERR_OUT_OF_MEMORY);
				failed++;
			}
		}
		report_during_flood = queue->get_statistics_text();
	}
};

TEST_CASE("[MessageQueue] Overflow during flush keeps queued messages intact") {
	CallQueue queue(nullptr, 2); // Two 4 KiB pages.
	QueueFlooder flooder;
	flooder.queue = &queue;
	flooder.payload.instantiate();

	CHECK(queue.push_callable(callable_mp(&flooder, &QueueFlooder::start_flood)) == OK);

	ERR_PRINT_OFF;
	const Error err = queue.flush();
	ERR_PRINT_ON;

	CHECK(err == OK);
	CHECK(flooder.failed == 3);
	CHECK(flooder.pushed > 0);
	// Every message that fit was called exactly once, with its argument intact.
	CHECK(flooder.flood_calls == flooder.pushed);
	CHECK(flooder.payload_refs_seen_bad == 0);
	// Every queued copy of the argument was released exactly once.
	CHECK(flooder.payload->get_reference_count() == 1);
	CHECK_FALSE(queue.has_messages());

	// The report names the flooder and counts only the messages still pending
	// (start_flood itself was running, so it is not listed).
	CHECK(flooder.report_during_flood.contains("TOTAL PAGES: 2"));
	CHECK(flooder.report_during_flood.contains(vformat("PENDING messages: %d.", flooder.pushed)));
	CHECK(flooder.report_during_flood.contains(vformat("CALL QueueFlooder::flood_target: %d.", flooder.pushed)));
	CHECK_FALSE(flooder.report_during_flood.contains("start_flood"));
}

TEST_CASE("[MessageQueue] Statistics outside a flush are read-only") {
	CallQueue queue(nullptr, 2);
	QueueFlooder flooder;
	flooder.queue = &queue;
	flooder.payload.instantiate();

	for (int i = 0; i < 5; i++) {
		CHECK(queue.push_callable(callable_mp(&flooder, &QueueFlooder::flood_target), flooder.payload) == OK);
	}
	CHECK(flooder.payload->get_reference_count() == 6);

	const String report = queue.get_statistics_text();
	CHECK(report.contains("PENDING messages: 5."));
	CHECK(report.contains("CALL QueueFlooder::flood_target: 5."));
	// Nothing was destroyed by reading the statistics.
	CHECK(flooder.payload->get_reference_count() == 6);

	CHECK(queue.flush() == OK);
	CHECK(flooder.flood_calls == 5);
	CHECK(flooder.payload->get_reference_count() == 1);
}

} // namespace TestMessageQueue
