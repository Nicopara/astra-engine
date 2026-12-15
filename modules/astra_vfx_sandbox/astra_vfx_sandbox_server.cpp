#include "astra_vfx_sandbox_server.h"

#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/templates/hash_set.h"

AstraVfxSandboxServer *AstraVfxSandboxServer::singleton = nullptr;

AstraVfxSandboxServer::AstraVfxSandboxServer() {
	singleton = this;
}

AstraVfxSandboxServer::~AstraVfxSandboxServer() {
	if (singleton == this) {
		singleton = nullptr;
	}
}

uint32_t AstraVfxSandboxServer::create_instance(const Ref<AstraVfxBundle> &p_bundle, const Transform3D &p_xform, uint32_t p_layers) {
	MutexLock lock(state_mutex);
	const uint32_t id = next_instance_id++;
	if (next_instance_id == 0u) {
		next_instance_id = 1u;
	}
	InstanceRecord rec;
	rec.snap.instance_id = id;
	rec.snap.bundle = p_bundle;
	rec.snap.global_transform = p_xform;
	rec.snap.layers = p_layers;
	rec.snap.seed = id;
	rec.snap.visible = true;
	if (p_bundle.is_valid()) {
		for (int i = 0; i < 4; ++i) {
			rec.snap.user_params[i] = p_bundle->get_user_param(i);
		}
	}
	instances[id] = rec;
	return id;
}

bool AstraVfxSandboxServer::destroy_instance(uint32_t p_id) {
	MutexLock lock(state_mutex);
	return instances.erase(p_id);
}

bool AstraVfxSandboxServer::update_instance(
		uint32_t p_id,
		const Ref<AstraVfxBundle> &p_bundle,
		const Transform3D &p_xform,
		uint32_t p_layers,
		float p_sim_time,
		float p_delta_time,
		uint32_t p_frame_index,
		uint32_t p_seed,
		bool p_visible,
		bool p_using_fallback,
		const Vector4 p_params[4]) {
	MutexLock lock(state_mutex);
	InstanceRecord *rec = instances.getptr(p_id);
	if (!rec) {
		return false;
	}
	rec->snap.bundle = p_bundle;
	rec->snap.global_transform = p_xform;
	rec->snap.layers = p_layers;
	rec->snap.sim_time = p_sim_time;
	rec->snap.delta_time = p_delta_time;
	rec->snap.frame_index = p_frame_index;
	rec->snap.seed = p_seed;
	rec->snap.visible = p_visible;
	rec->using_fallback = p_using_fallback;
	if (p_params) {
		for (int i = 0; i < 4; ++i) {
			rec->snap.user_params[i] = p_params[i];
		}
	}
	return true;
}

bool AstraVfxSandboxServer::reset_instance(uint32_t p_id) {
	MutexLock lock(state_mutex);
	InstanceRecord *rec = instances.getptr(p_id);
	if (!rec) {
		return false;
	}
	rec->snap.reset_epoch++;
	rec->snap.sim_time = 0.0f;
	rec->snap.frame_index = 0u;
	return true;
}

void AstraVfxSandboxServer::copy_render_snapshots(LocalVector<AstraVfxInstanceSnapshot> &r_out, Vector3 &r_wind, int &r_quality_tier) const {
	MutexLock lock(state_mutex);
	r_out.clear();
	r_out.reserve(instances.size());
	for (const KeyValue<uint32_t, InstanceRecord> &kv : instances) {
		if (!kv.value.using_fallback && kv.value.snap.visible && kv.value.snap.bundle.is_valid()) {
			r_out.push_back(kv.value.snap);
		}
	}
	r_wind = global_wind;
	r_quality_tier = quality_tier;
}

void AstraVfxSandboxServer::record_render_stats(uint32_t p_compiled_bundles, uint32_t p_dispatches, double p_render_cpu_us, uint64_t p_vram_bytes, const String &p_last_error, uint32_t p_error_code) {
	MutexLock lock(state_mutex);
	telemetry.compiled_bundles = p_compiled_bundles;
	telemetry.gpu_dispatch_count = p_dispatches;
	telemetry.render_cpu_us = p_render_cpu_us;
	telemetry.vram_bytes = p_vram_bytes;
	if (!p_last_error.is_empty() || p_error_code != 0u) {
		last_compile_error = p_last_error;
		telemetry.last_error_code = p_error_code;
	}
}

void AstraVfxSandboxServer::record_bake_stats(double p_bake_ms) {
	MutexLock lock(state_mutex);
	telemetry.bake_count++;
	telemetry.last_bake_ms = p_bake_ms;
}

void AstraVfxSandboxServer::record_compile_stats(double p_compile_ms, uint32_t p_error_code, const String &p_error) {
	MutexLock lock(state_mutex);
	telemetry.last_compile_ms = p_compile_ms;
	telemetry.last_error_code = p_error_code;
	if (!p_error.is_empty() || p_error_code == 0u) {
		last_compile_error = p_error;
	}
}

Error AstraVfxSandboxServer::reload_bundle(const String &p_res_path) {
	if (p_res_path.is_empty()) {
		return ERR_INVALID_PARAMETER;
	}

	LocalVector<Ref<AstraVfxBundle>> matched;
	{
		MutexLock lock(state_mutex);
		for (KeyValue<uint32_t, InstanceRecord> &kv : instances) {
			if (kv.value.snap.bundle.is_valid() && kv.value.snap.bundle->get_bundle_file_path() == p_res_path) {
				matched.push_back(kv.value.snap.bundle);
			}
		}
	}

	Error last_err = OK;
	bool reloaded_any = false;
	for (uint32_t i = 0; i < matched.size(); ++i) {
		const Error err = matched[i]->load_from_json_file(p_res_path);
		if (err != OK) {
			last_err = err;
		} else {
			reloaded_any = true;
		}
	}

	if (!reloaded_any) {
		Ref<AstraVfxBundle> loaded = ResourceLoader::load(p_res_path, "AstraVfxBundle", ResourceFormatLoader::CACHE_MODE_IGNORE, &last_err);
		if (loaded.is_null()) {
			Ref<AstraVfxBundle> direct;
			direct.instantiate();
			last_err = direct->load_from_json_file(p_res_path);
			if (last_err != OK) {
				return last_err;
			}
		}
	} else {
		Ref<Resource> cached = ResourceCache::get_ref(p_res_path);
		Ref<AstraVfxBundle> cached_bundle = cached;
		if (cached_bundle.is_valid()) {
			cached_bundle->load_from_json_file(p_res_path);
		}
	}

	{
		MutexLock lock(state_mutex);
		telemetry.reload_count++;
		if (last_err == OK) {
			telemetry.last_error_code = 0u;
			last_compile_error = String();
		}
	}
	return last_err;
}

PackedStringArray AstraVfxSandboxServer::list_bundle_paths() const {
	MutexLock lock(state_mutex);
	HashSet<String> seen;
	PackedStringArray out;
	for (const KeyValue<uint32_t, InstanceRecord> &kv : instances) {
		if (kv.value.snap.bundle.is_valid()) {
			const String path = kv.value.snap.bundle->get_bundle_file_path();
			if (!path.is_empty() && !seen.has(path)) {
				seen.insert(path);
				out.push_back(path);
			}
		}
	}
	return out;
}

void AstraVfxSandboxServer::set_global_wind(const Vector3 &p_wind) {
	MutexLock lock(state_mutex);
	global_wind = p_wind;
}

Vector3 AstraVfxSandboxServer::get_global_wind() const {
	MutexLock lock(state_mutex);
	return global_wind;
}

void AstraVfxSandboxServer::set_quality_tier(int p_tier) {
	MutexLock lock(state_mutex);
	quality_tier = CLAMP(p_tier, 0, 3);
}

int AstraVfxSandboxServer::get_quality_tier() const {
	MutexLock lock(state_mutex);
	return quality_tier;
}

String AstraVfxSandboxServer::get_last_compile_error() const {
	MutexLock lock(state_mutex);
	return last_compile_error;
}

AstraVfxTelemetryData AstraVfxSandboxServer::get_telemetry_pod() const {
	MutexLock lock(state_mutex);
	AstraVfxTelemetryData out = telemetry;
	uint32_t active = 0u;
	uint32_t fallbacks = 0u;
	for (const KeyValue<uint32_t, InstanceRecord> &kv : instances) {
		if (kv.value.snap.visible) {
			active++;
			if (kv.value.using_fallback) {
				fallbacks++;
			}
		}
	}
	out.active_instances = active;
	out.fallback_instances = fallbacks;
	return out;
}

Dictionary AstraVfxSandboxServer::get_telemetry() const {
	const AstraVfxTelemetryData t = get_telemetry_pod();
	Dictionary d;
	d["active_instances"] = t.active_instances;
	d["compiled_bundles"] = t.compiled_bundles;
	d["fallback_instances"] = t.fallback_instances;
	d["reload_count"] = t.reload_count;
	d["bake_count"] = t.bake_count;
	d["last_error_code"] = t.last_error_code;
	d["gpu_dispatch_count"] = t.gpu_dispatch_count;
	d["render_cpu_us"] = t.render_cpu_us;
	d["last_bake_ms"] = t.last_bake_ms;
	d["last_compile_ms"] = t.last_compile_ms;
	d["vram_bytes"] = uint64_t(t.vram_bytes);
	d["last_compile_error"] = get_last_compile_error();
	return d;
}

void AstraVfxSandboxServer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("reload_bundle", "res_path"), &AstraVfxSandboxServer::reload_bundle);
	ClassDB::bind_method(D_METHOD("list_bundle_paths"), &AstraVfxSandboxServer::list_bundle_paths);
	ClassDB::bind_method(D_METHOD("set_global_wind", "wind"), &AstraVfxSandboxServer::set_global_wind);
	ClassDB::bind_method(D_METHOD("get_global_wind"), &AstraVfxSandboxServer::get_global_wind);
	ClassDB::bind_method(D_METHOD("set_quality_tier", "tier"), &AstraVfxSandboxServer::set_quality_tier);
	ClassDB::bind_method(D_METHOD("get_quality_tier"), &AstraVfxSandboxServer::get_quality_tier);
	ClassDB::bind_method(D_METHOD("get_last_compile_error"), &AstraVfxSandboxServer::get_last_compile_error);
	ClassDB::bind_method(D_METHOD("get_telemetry"), &AstraVfxSandboxServer::get_telemetry);
}
