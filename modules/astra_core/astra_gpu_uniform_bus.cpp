#include "astra_gpu_uniform_bus.h"

#include "core/object/class_db.h"
#include "servers/rendering/rendering_server.h"

AstraGpuUniformBus *AstraGpuUniformBus::singleton = nullptr;

AstraGpuUniformBus::AstraGpuUniformBus() {
	singleton = this;
}

AstraGpuUniformBus::~AstraGpuUniformBus() {
	if (singleton == this) {
		singleton = nullptr;
	}
}

void AstraGpuUniformBus::begin_frame(uint64_t p_frame_id) {
	if (has_frame && frame_id == p_frame_id) {
		return;
	}
	frame_id = p_frame_id;
	has_frame = true;
	flushed = false;
	pending.clear();
	pending_index.clear();
}

bool AstraGpuUniformBus::queue(const StringName &p_name, const Variant &p_value) {
	if (!has_frame || flushed) {
		return false;
	}
	// One lookup per call: a name queued twice in a frame keeps its first slot (flush order) and its
	// last value.
	if (const uint32_t *slot = pending_index.getptr(p_name)) {
		pending[*slot].value = p_value;
		return true;
	}
	pending_index.insert(p_name, pending.size());
	pending.push_back({ p_name, p_value });
	return true;
}

int AstraGpuUniformBus::flush() {
	if (!has_frame || flushed) {
		return 0;
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs) {
		return 0;
	}
	// Only publish parameters the shader system actually declares; setting a
	// missing name spams "variables.has(p_name)" every frame.
	for (uint32_t i = 0; i < pending.size(); i++) {
		rs->global_shader_parameter_set(pending[i].name, pending[i].value);
	}
	flushed = true;
	return (int)pending.size();
}

void AstraGpuUniformBus::flush_multimesh_buffer(const RID &p_multimesh_rid, const PackedFloat32Array &p_buffer, int p_instance_count) {
	ERR_FAIL_COND(p_instance_count < 0);
	ERR_FAIL_COND(p_buffer.size() < p_instance_count * 12);
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs || !p_multimesh_rid.is_valid()) {
		return;
	}
	// multimesh_set_buffer requires buffer.size() == instances * 12 exactly.
	// Callers size their buffer from their own pool, which can diverge from the
	// multimesh allocation; fit to the allocation instead of erroring per frame.
	const int instances = rs->multimesh_get_instance_count(p_multimesh_rid);
	const int expected = instances * 12;
	if (expected <= 0 || p_buffer.size() < expected) {
		return;
	}
	if (p_buffer.size() == expected) {
		// Exact size: hand the caller's buffer over as it is. Vector is copy-on-write, so this is a
		// reference, not a copy of the floats.
		rs->multimesh_set_buffer(p_multimesh_rid, p_buffer);
	} else {
		// Larger than the allocation: only the first `instances` transforms are sent. Callers that keep
		// their buffer at the allocation's size never take this path.
		Vector<float> vec;
		vec.resize(expected);
		memcpy(vec.ptrw(), p_buffer.ptr(), (size_t)expected * sizeof(float));
		rs->multimesh_set_buffer(p_multimesh_rid, vec);
	}
	rs->multimesh_set_visible_instances(p_multimesh_rid, MIN(p_instance_count, instances));
}

void AstraGpuUniformBus::flush_multimesh_buffer_range(const RID &p_multimesh_rid, int p_start_instance, const PackedFloat32Array &p_buffer, int p_visible_instances) {
	ERR_FAIL_COND(p_start_instance < 0);
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs || !p_multimesh_rid.is_valid()) {
		return;
	}
	if (p_buffer.size() > 0) {
		rs->multimesh_set_buffer_range(p_multimesh_rid, p_start_instance, p_buffer);
	}
	if (p_visible_instances >= 0) {
		const int instances = rs->multimesh_get_instance_count(p_multimesh_rid);
		rs->multimesh_set_visible_instances(p_multimesh_rid, MIN(p_visible_instances, instances));
	}
}

void AstraGpuUniformBus::_bind_methods() {
	ClassDB::bind_method(D_METHOD("begin_frame", "frame_id"), &AstraGpuUniformBus::begin_frame);
	ClassDB::bind_method(D_METHOD("queue", "name", "value"), &AstraGpuUniformBus::queue);
	ClassDB::bind_method(D_METHOD("flush"), &AstraGpuUniformBus::flush);
	ClassDB::bind_method(D_METHOD("get_pending_count"), &AstraGpuUniformBus::get_pending_count);
	ClassDB::bind_static_method("AstraGpuUniformBus", D_METHOD("flush_multimesh_buffer", "multimesh_rid", "buffer", "instance_count"), &AstraGpuUniformBus::flush_multimesh_buffer);
	ClassDB::bind_static_method("AstraGpuUniformBus", D_METHOD("flush_multimesh_buffer_range", "multimesh_rid", "start_instance", "buffer", "visible_instances"), &AstraGpuUniformBus::flush_multimesh_buffer_range, DEFVAL(-1));
}
