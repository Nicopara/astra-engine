#pragma once

#include "astra_vfx_bundle.h"
#include "astra_vfx_types.h"

#include "core/math/projection.h"
#include "core/math/transform_3d.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid.h"
#include "servers/rendering/rendering_device.h"

struct AstraVfxInstanceSnapshot {
	uint32_t instance_id = 0;
	Transform3D global_transform;
	uint32_t layers = 1u;
	float sim_time = 0.0f;
	float delta_time = 0.0f;
	uint32_t frame_index = 0u;
	uint32_t seed = 1u;
	uint64_t reset_epoch = 0;
	bool visible = true;
	Vector4 user_params[4];
	Ref<AstraVfxBundle> bundle;
};

struct AstraVfxViewContext {
	RID framebuffer;
	Size2i viewport_size;
	RID depth_texture;
	Transform3D camera_transform;
	Projection view_projection;
	float z_near = 0.05f;
	float z_far = 4000.0f;
	float sim_time_global = 0.0f;
	float time_step = 0.0166667f;
	Vector3 global_wind;
	uint32_t visible_layers = 0xffffffffu;
	bool run_compute = true;
	bool clear_color = false;
};

class AstraVfxRdRunner {
public:
	struct BundleGpuEntry {
		RID compute_shader;
		RID compute_pipeline;
		RID render_shader;
		HashMap<uint64_t, RID> render_pipelines;
		uint64_t content_hash = 0;
		uint64_t revision = 0;
		bool compile_failed = false;
		String last_error;
	};

	struct InstanceGpuEntry {
		RID particle_ssbo;
		RID indirect_ssbo;
		RID scratch_ssbo;
		RID frame_ubo;
		RID compute_set0;
		RID compute_set1;
		RID render_set1;
		HashMap<uint64_t, RID> render_set0_by_depth;
		uint64_t bound_bundle_id = 0;
		uint64_t bound_revision = 0;
		uint32_t capacity = 0;
		uint32_t scratch_bytes = 0;
		uint64_t last_reset_epoch = 0;
		bool valid = false;
	};

private:
	RenderingDevice *rd = nullptr;
	bool is_main_rd = false;
	RID dummy_depth_tex;
	RID depth_sampler;

	HashMap<uint64_t, BundleGpuEntry> bundles;
	HashMap<uint32_t, InstanceGpuEntry> instances;

	String last_compile_error;
	uint32_t last_error_code = 0;

	bool _ensure_common_resources();
	void _destroy_bundle_entry(BundleGpuEntry &r_entry);
	void _destroy_instance_entry(InstanceGpuEntry &r_entry);
	BundleGpuEntry *_ensure_bundle_compiled(const Ref<AstraVfxBundle> &p_bundle);
	InstanceGpuEntry *_ensure_instance_gpu(const AstraVfxInstanceSnapshot &p_snap, BundleGpuEntry *p_bundle_gpu);
	RID _ensure_render_pipeline(BundleGpuEntry *p_bundle_gpu, const Ref<AstraVfxBundle> &p_bundle, RD::FramebufferFormatID p_fb_fmt);
	RID _ensure_render_set0(InstanceGpuEntry *p_inst_gpu, BundleGpuEntry *p_bundle_gpu, RID p_depth_tex);

public:
	explicit AstraVfxRdRunner(RenderingDevice *p_rd, bool p_is_main_rd = false);
	~AstraVfxRdRunner();

	static bool compile_bundle_spirv(RenderingDevice *p_rd, const Ref<AstraVfxBundle> &p_bundle, PackedByteArray &r_comp, PackedByteArray &r_vert, PackedByteArray &r_frag, String &r_error);

	uint32_t step_and_render_view(const AstraVfxViewContext &p_view, const LocalVector<AstraVfxInstanceSnapshot> &p_snapshots, uint32_t *r_dispatches = nullptr);
	void prune_dead_instances(const LocalVector<AstraVfxInstanceSnapshot> &p_live);
	void shutdown();

	uint32_t get_compiled_bundle_count() const;
	uint64_t get_estimated_vram_bytes() const;
	String get_last_compile_error() const { return last_compile_error; }
	uint32_t get_last_error_code() const { return last_error_code; }
};
