#pragma once

#include "core/object/object.h"
#include "core/string/string_name.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/variant/variant.h"

#include <cstdint>

class AstraGpuUniformBus : public Object {
	GDCLASS(AstraGpuUniformBus, Object);

private:
	struct UniformEntry {
		StringName name;
		Variant value;
	};

	static AstraGpuUniformBus *singleton;

	LocalVector<UniformEntry> pending;
	// Slot of each queued name in `pending`, so queue() is O(1) instead of a scan of the frame's queue.
	HashMap<StringName, uint32_t> pending_index;
	uint64_t frame_id = 0;
	bool has_frame = false;
	bool flushed = false;

protected:
	static void _bind_methods();

public:
	static AstraGpuUniformBus *get_singleton() { return singleton; }

	AstraGpuUniformBus();
	~AstraGpuUniformBus();

	void begin_frame(uint64_t p_frame_id);
	bool queue(const StringName &p_name, const Variant &p_value);
	int flush();
	int get_pending_count() const { return (int)pending.size(); }

	static void flush_multimesh_buffer(const RID &p_multimesh_rid, const PackedFloat32Array &p_buffer, int p_instance_count);
	static void flush_multimesh_buffer_range(const RID &p_multimesh_rid, int p_start_instance, const PackedFloat32Array &p_buffer, int p_visible_instances = -1);
};
