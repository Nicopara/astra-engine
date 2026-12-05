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
}

bool AstraGpuUniformBus::queue(const StringName &p_name, const Variant &p_value) {
	if (!has_frame || flushed) {
		return false;
	}
	for (uint32_t i = 0; i < pending.size(); i++) {
		if (pending[i].name == p_name) {
			pending[i].value = p_value;
			return true;
		}
	}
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
	Vector<float> vec;
	vec.resize(p_buffer.size());
	memcpy(vec.ptrw(), p_buffer.ptr(), (size_t)p_buffer.size() * sizeof(float));
	rs->multimesh_set_buffer(p_multimesh_rid, vec);
	rs->multimesh_set_visible_instances(p_multimesh_rid, p_instance_count);
}

void AstraGpuUniformBus::_bind_methods() {
	ClassDB::bind_method(D_METHOD("begin_frame", "frame_id"), &AstraGpuUniformBus::begin_frame);
	ClassDB::bind_method(D_METHOD("queue", "name", "value"), &AstraGpuUniformBus::queue);
	ClassDB::bind_method(D_METHOD("flush"), &AstraGpuUniformBus::flush);
	ClassDB::bind_method(D_METHOD("get_pending_count"), &AstraGpuUniformBus::get_pending_count);
	ClassDB::bind_static_method("AstraGpuUniformBus", D_METHOD("flush_multimesh_buffer", "multimesh_rid", "buffer", "instance_count"), &AstraGpuUniformBus::flush_multimesh_buffer);
}
