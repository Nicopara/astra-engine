#pragma once

#include "astra_vfx_rd_runner.h"

#include "core/object/object.h"
#include "core/os/mutex.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"

class AstraVfxSandboxServer : public Object {
	GDCLASS(AstraVfxSandboxServer, Object);

private:
	struct InstanceRecord {
		AstraVfxInstanceSnapshot snap;
		bool using_fallback = false;
	};

	static AstraVfxSandboxServer *singleton;

	mutable Mutex state_mutex;
	HashMap<uint32_t, InstanceRecord> instances;
	uint32_t next_instance_id = 1u;

	Vector3 global_wind;
	int quality_tier = 2; // 0 = Low (prefer baked fallback), 1 = Medium, 2 = High, 3 = Epic
	String last_compile_error;
	AstraVfxTelemetryData telemetry;

protected:
	static void _bind_methods();

public:
	static AstraVfxSandboxServer *get_singleton() { return singleton; }

	AstraVfxSandboxServer();
	~AstraVfxSandboxServer() override;

	uint32_t create_instance(const Ref<AstraVfxBundle> &p_bundle, const Transform3D &p_xform = Transform3D(), uint32_t p_layers = 1u);
	bool destroy_instance(uint32_t p_id);
	bool update_instance(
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
			const Vector4 p_params[4]);
	bool reset_instance(uint32_t p_id);

	void copy_render_snapshots(LocalVector<AstraVfxInstanceSnapshot> &r_out, Vector3 &r_wind, int &r_quality_tier) const;
	void record_render_stats(uint32_t p_compiled_bundles, uint32_t p_dispatches, double p_render_cpu_us, uint64_t p_vram_bytes, const String &p_last_error, uint32_t p_error_code);
	void record_bake_stats(double p_bake_ms);
	void record_compile_stats(double p_compile_ms, uint32_t p_error_code, const String &p_error);

	Error reload_bundle(const String &p_res_path);
	PackedStringArray list_bundle_paths() const;

	void set_global_wind(const Vector3 &p_wind);
	Vector3 get_global_wind() const;

	void set_quality_tier(int p_tier);
	int get_quality_tier() const;

	String get_last_compile_error() const;
	Dictionary get_telemetry() const;
	AstraVfxTelemetryData get_telemetry_pod() const;
};
