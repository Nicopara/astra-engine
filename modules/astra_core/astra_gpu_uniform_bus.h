#pragma once

#include "core/object/object.h"
#include "core/string/string_name.h"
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
};
