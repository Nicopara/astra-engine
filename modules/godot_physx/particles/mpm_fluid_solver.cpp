/**************************************************************************/
/*  mpm_fluid_solver.cpp                                                  */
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

#include "mpm_fluid_solver.h"

#include "../godot_physx_shader_parse.h"
#include "mpm_bs_bdispatch.glsl.gen.h"
#include "mpm_bs_binsert.glsl.gen.h"
#include "mpm_bs_clear.glsl.gen.h"
#include "mpm_bs_clearnodes.glsl.gen.h"
#include "mpm_bs_couple.glsl.gen.h"
#include "mpm_bs_g2p.glsl.gen.h"
#include "mpm_bs_grid.glsl.gen.h"
#include "mpm_bs_march.glsl.gen.h"
#include "mpm_bs_p2g_mass.glsl.gen.h"
#include "mpm_bs_p2g_mom.glsl.gen.h"
#include "mpm_bs_render.glsl.gen.h"
#include "mpm_bs_surface.glsl.gen.h"
#include "mpm_clear.glsl.gen.h"
#include "mpm_couple.glsl.gen.h"
#include "mpm_g2p.glsl.gen.h"
#include "mpm_grid.glsl.gen.h"
#include "mpm_march.glsl.gen.h"
#include "mpm_p2g_mass.glsl.gen.h"
#include "mpm_p2g_mom.glsl.gen.h"
#include "mpm_render.glsl.gen.h"
#include "mpm_surface.glsl.gen.h"

#include "core/io/marshalls.h"
#include "core/math/math_funcs.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "scene/resources/texture.h"
#include "servers/display/display_server.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_device_binds.h"
#include "servers/rendering/rendering_server.h"

namespace {
constexpr int FLOATS_PER_PARTICLE = 32; // 8 * vec4 (x/v/C x3/F x3)
constexpr int FLOATS_PER_COLLIDER = 16; // 4 * vec4 (c0..c3)
constexpr int MAX_COLLIDERS = 32; // analytic colliders per step (rigid bodies + expanded debris chunks)
constexpr uint32_t PARAMS_BYTES = 192; // 12 * vec4, std140 (matches mpm_fluid_inc.glsl and mpm_block_inc.glsl)
constexpr float IMP_FIXED = 1024.0f;
constexpr float ABSORB_Y_FIXED = 64.0f; // mirrors ABSORB_Y_FIXED in mpm_block_inc.glsl -- keep in sync
constexpr uint32_t GROUP = 64;
constexpr uint32_t TRI_BUDGET = 200000; // isosurface triangle cap
constexpr int BCELLS = 64; // block-sparse: cells per 4^3 block
constexpr uint32_t ABSORB_SLOTS = 256; // mirrors ABSORB_SLOTS in mpm_block_inc.glsl
constexpr uint32_t ABSORB_OUT_BYTES = ABSORB_SLOTS * 8u * sizeof(uint32_t); // one AbsorbBucket
static_assert(ABSORB_OUT_BYTES % 4u == 0, "buffer_clear needs a size that is a multiple of 4");
constexpr int ABSORB_FIELD_HEADER_BYTES = 48; // 3 * vec4 (meta0, meta1, dims)
constexpr float ABSORB_DRY_SENTINEL = -1e20f;
constexpr int MAX_BLOB_ATTRACTORS = 32; // analytic attractor blobs per upload
constexpr int BLOB_ATTRACTORS_BYTES = 16 + MAX_BLOB_ATTRACTORS * 32; // ivec4 meta + vec4 centers[32] + vec4 vels[32]
constexpr float EOS_GAMMA = 7.0f; // mirrors GAMMA in mpm_block_inc.glsl -- keep in sync
// Safety factor on the elastic-wave CFL below. Empirically bisected against
// a real repro (see the stiffness clamp's own note), not derived from
// theory alone -- a naive linear sound-speed estimate (0.4, matching real
// fluids/MLS-MPM literature) put the safe ceiling at ~2100 for that repro's
// particle_size/mpm_substeps, but stiffness=300 (let alone 2100) was still
// visibly unstable; only ~200 and below held up. The gap is the EOS's own
// nonlinearity this linear estimate doesn't capture (the density ratio's
// hard clamp to 2.0 means pressure can still swing hard and fast near that
// ceiling even though it never exceeds it) -- 0.12 reproduces the real
// ~200 boundary with a small margin, at least for this repro; revisit if a
// future repro at very different particle_size/substeps disagrees.
constexpr float STIFFNESS_CFL_SAFETY = 0.12f;
// Explicit P-wave CFL safety factor for DMM elastoplastic / brittle solids.
constexpr float SOLID_CFL_SAFETY = 0.35f;

static float _seed_toughness_jitter(int p_idx, float p_amp) {
	if (p_amp <= 0.0f) {
		return 1.0f;
	}
	uint32_t x = (uint32_t)p_idx * 2654435761u;
	x ^= x >> 16;
	x *= 2246822519u;
	x ^= x >> 13;
	const float u = (float)(x & 0xFFFFu) / 32767.5f - 1.0f; // [-1, 1]
	return CLAMP(1.0f + CLAMP(p_amp, 0.0f, 0.45f) * u, 0.5f, 1.5f);
}

uint32_t groups_for(int p_count) {
	return (uint32_t)((p_count + (int)GROUP - 1) / (int)GROUP);
}

uint32_t next_pow2(uint32_t v) {
	v--;
	v |= v >> 1;
	v |= v >> 2;
	v |= v >> 4;
	v |= v >> 8;
	v |= v >> 16;
	return v + 1;
}

// A bake is only negative in a thin skin behind each surface, and positive again past it: fluid that
// got through a closed mesh's skin would be free inside it, and a skin thinner than a grid cell is easy
// to get through. So what can't be reached from the box's edges without crossing a skin is solid: its
// voxels become negative, further from the outside the deeper in. An open mesh is reached from outside
// through its opening, and keeps its hollow. Returns whether anything was enclosed.
//
// The skin has gaps: behind a concave edge, what's behind each triangle spreads apart, and a voxel there
// reads as just outside the nearest triangle. So the search from outside stops a voxel short of any
// surface, which no such gap gets through (an opening under two voxels wide closes too).
bool _fill_enclosed_voxels(float *r_voxels, const Vector3i &p_size, float p_voxel) {
	const int64_t count = (int64_t)p_size.x * p_size.y * p_size.z;
	const int64_t steps[3] = { 1, p_size.x, (int64_t)p_size.x * p_size.y };
	const int axis_size[3] = { p_size.x, p_size.y, p_size.z };

	LocalVector<uint32_t> depth; // 0: reached from outside (or not yet looked at)
	depth.resize(count);
	LocalVector<uint8_t> outside;
	outside.resize(count);
	memset(outside.ptr(), 0, count);

	LocalVector<uint32_t> front;
	for (int z = 0; z < p_size.z; z++) {
		for (int y = 0; y < p_size.y; y++) {
			for (int x = 0; x < p_size.x; x++) {
				const bool edge = x == 0 || y == 0 || z == 0 || x == p_size.x - 1 || y == p_size.y - 1 || z == p_size.z - 1;
				const int64_t at = x + y * steps[1] + z * steps[2];
				if (edge && r_voxels[at] >= p_voxel) {
					outside[at] = 1;
					front.push_back((uint32_t)at);
				}
			}
		}
	}

	const auto neighbors = [&](int64_t p_at, auto &&p_visit) {
		const int coord[3] = { (int)(p_at % p_size.x), (int)((p_at / p_size.x) % p_size.y), (int)(p_at / steps[2]) };
		for (int axis = 0; axis < 3; axis++) {
			if (coord[axis] > 0) {
				p_visit(p_at - steps[axis]);
			}
			if (coord[axis] < axis_size[axis] - 1) {
				p_visit(p_at + steps[axis]);
			}
		}
	};

	// What can be reached from outside.
	while (!front.is_empty()) {
		const uint32_t at = front[front.size() - 1];
		front.resize(front.size() - 1);
		neighbors(at, [&](int64_t p_next) {
			if (!outside[p_next] && r_voxels[p_next] >= p_voxel) {
				outside[p_next] = 1;
				front.push_back((uint32_t)p_next);
			}
		});
	}

	bool enclosed = false;
	for (int64_t at = 0; at < count && !enclosed; at++) {
		enclosed = !outside[at] && r_voxels[at] >= p_voxel;
	}

	// That stopped short of the surface. With nothing enclosed, all that's left outside is what's positive.
	// Otherwise the voxels it left on the outside of the skin are within two steps.
	if (!enclosed) {
		for (int64_t at = 0; at < count; at++) {
			outside[at] = r_voxels[at] >= 0.0f;
		}
	}
	LocalVector<uint32_t> skin;
	for (int pass = 0; enclosed && pass < 2; pass++) {
		skin.clear();
		for (int64_t at = 0; at < count; at++) {
			if (!outside[at]) {
				continue;
			}
			neighbors(at, [&](int64_t p_next) {
				if (!outside[p_next] && r_voxels[p_next] >= 0.0f && r_voxels[p_next] < p_voxel) {
					skin.push_back((uint32_t)p_next);
				}
			});
		}
		for (uint32_t i = 0; i < skin.size(); i++) {
			outside[skin[i]] = 1;
		}
	}

	// How far in the rest is. The first layer keeps its baked distance: that's where the surface is. This
	// is for a wall's insides too: baked, they rise to zero again at its far side, which would push fluid
	// that got that far through the wall.
	memset(depth.ptr(), 0, count * sizeof(uint32_t));
	LocalVector<uint32_t> layer;
	for (int64_t at = 0; at < count; at++) {
		if (outside[at]) {
			continue;
		}
		bool touches = false;
		neighbors(at, [&](int64_t p_next) { touches = touches || outside[p_next]; });
		if (touches) {
			depth[at] = 1;
			r_voxels[at] = -Math::abs(r_voxels[at]);
			layer.push_back((uint32_t)at);
		}
	}
	uint32_t reached = 1;
	while (!layer.is_empty()) {
		reached++;
		front.clear();
		for (uint32_t i = 0; i < layer.size(); i++) {
			neighbors(layer[i], [&](int64_t p_next) {
				if (!outside[p_next] && depth[p_next] == 0) {
					depth[p_next] = reached;
					r_voxels[p_next] = -(float)(reached - 1) * p_voxel;
					front.push_back((uint32_t)p_next);
				}
			});
		}
		SWAP(layer, front);
	}
	// Enclosed without a skin next to the outside (a mesh filling the box's edges).
	for (int64_t at = 0; at < count; at++) {
		if (!outside[at] && depth[at] == 0) {
			r_voxels[at] = -p_voxel;
		}
	}
	return enclosed;
}

RID _rt_create_sdf_buffer(RenderingDevice *p_rd, const PackedByteArray &p_voxels) {
	if (p_voxels.is_empty()) {
		PackedByteArray none; // a shader's binding always needs a buffer
		none.resize(16);
		memset(none.ptrw(), 0, none.size());
		return p_rd->storage_buffer_create(none.size(), none);
	}
	return p_rd->storage_buffer_create(p_voxels.size(), p_voxels);
}
} // namespace

/* ===================================================================== */
/*  MPMFluidSolverGPU -- everything that touches the RenderingDevice.      */
/*  Every method here runs on the render thread (posted via                */
/*  RenderingServer::call_on_render_thread) except the destructor, which   */
/*  runs wherever the last Ref is dropped.                                 */
/* ===================================================================== */

void MPMFluidSolverGPU::rt_compile(Ref<MPMFluidSolverGPU> p_self) {
	if (rd == nullptr) {
		return;
	}
	const char *src[PASS_COUNT] = {
		mpm_clear_shader_glsl,
		mpm_p2g_mass_shader_glsl,
		mpm_p2g_mom_shader_glsl,
		mpm_grid_shader_glsl,
		mpm_couple_shader_glsl,
		mpm_g2p_shader_glsl,
		mpm_surface_shader_glsl,
		mpm_march_shader_glsl,
		mpm_render_shader_glsl,
		mpm_bs_clear_shader_glsl,
		mpm_bs_binsert_shader_glsl,
		mpm_bs_bdispatch_shader_glsl,
		mpm_bs_clearnodes_shader_glsl,
		mpm_bs_p2g_mass_shader_glsl,
		mpm_bs_p2g_mom_shader_glsl,
		mpm_bs_grid_shader_glsl,
		mpm_bs_couple_shader_glsl,
		mpm_bs_g2p_shader_glsl,
		mpm_bs_surface_shader_glsl,
		mpm_bs_march_shader_glsl,
		mpm_bs_render_shader_glsl,
	};
	for (int i = 0; i < PASS_COUNT; i++) {
		// PASS_BS_MARCH is compiled lazily (see _ensure_bs_march_pipeline()), not
		// here -- a defense-in-depth precaution left in place after root-causing
		// and fixing a real hang in this shader's own source (see the big comment
		// at the top of mpm_bs_march.glsl for the full story: on a confirmed RTX
		// 5070/Blackwell + driver combination, compute_pipeline_create() hung
		// outright compiling the shader's old normal-computation approach). Even
		// with that fixed, there's no reason to pay this pipeline's compile cost
		// for every granular/non-surface MPM instance, which never dispatch it.
		if (i == PASS_BS_MARCH) {
			continue;
		}
		Ref<RDShaderFile> sf;
		sf.instantiate();
		if (physx_parse_shader(sf, src[i]) != OK) {
			ERR_PRINT(vformat("MPMFluidSolver: compute shader %d failed to compile.", i));
			return;
		}
		shader[i] = rd->shader_create_from_spirv(sf->get_spirv_stages());
		ERR_FAIL_COND(shader[i].is_null());
		pipeline[i] = rd->compute_pipeline_create(shader[i]);
		ERR_FAIL_COND(pipeline[i].is_null());
	}
	_shaders_ok = true;
}

bool MPMFluidSolverGPU::_ensure_bs_march_pipeline() {
	if (pipeline[PASS_BS_MARCH].is_valid()) {
		return true;
	}
	Ref<RDShaderFile> sf;
	sf.instantiate();
	if (physx_parse_shader(sf, mpm_bs_march_shader_glsl) != OK) {
		ERR_PRINT("MPMFluidSolver: block-sparse march (isosurface) shader failed to compile.");
		return false;
	}
	shader[PASS_BS_MARCH] = rd->shader_create_from_spirv(sf->get_spirv_stages());
	if (shader[PASS_BS_MARCH].is_null()) {
		return false;
	}
	pipeline[PASS_BS_MARCH] = rd->compute_pipeline_create(shader[PASS_BS_MARCH]);
	return pipeline[PASS_BS_MARCH].is_valid();
}

void MPMFluidSolverGPU::_rt_free_buffers() {
	if (uset_mesh.is_valid()) {
		rd->free_rid(uset_mesh);
		uset_mesh = RID();
	}
	// Uniform sets first: RD auto-frees a uniform set when a buffer it references
	// is freed, so freeing the buffers first leaves these RIDs dangling.
	for (int i = 0; i < PASS_COUNT; i++) {
		if (uset[i].is_valid()) {
			rd->free_rid(uset[i]);
			uset[i] = RID();
		}
	}
	RID *bufs[] = { &buf_params, &buf_particles, &buf_grid_i, &buf_grid_v, &buf_colliders, &buf_cimp, &buf_mm, &buf_surf, &buf_mverts, &buf_mnorms, &buf_mcount, &buf_bhash, &buf_bhash_val, &buf_bkey, &buf_bcounts, &buf_bargs, &buf_sdf, &buf_absorb_field, &buf_absorb_out, &buf_blob_attractors };
	for (RID *b : bufs) {
		if (b->is_valid()) {
			rd->free_rid(*b);
			*b = RID();
		}
	}
	absorb_enabled = false;
	absorb_buf_bytes = 0;
	_submitted_absorb = false;
}

void MPMFluidSolverGPU::_rt_rebuild_uniform_sets() {
	if (uset_mesh.is_valid()) {
		rd->free_rid(uset_mesh);
		uset_mesh = RID();
	}
	for (int p = 0; p < PASS_COUNT; p++) {
		if (uset[p].is_valid()) {
			rd->free_rid(uset[p]);
			uset[p] = RID();
		}
	}

	// Only the passes for this build's path get a uniform set. Dense passes bind
	// mpm_fluid_inc.glsl's 8 bindings; block-sparse passes bind mpm_block_inc's 12
	// (PASS_BS_BDISPATCH also the indirect args, see buf_bargs), plus the SDF at
	// 13 and the terrain/water absorption pair at 14/15. Unused bindings are
	// ignored by uniform_set_create, so every bs pass can share the layout.
	const RID by_binding[13] = { buf_params, buf_particles, buf_grid_i, buf_grid_v, buf_colliders, buf_cimp, buf_mm, buf_surf, buf_bhash, buf_bhash_val, buf_bkey, buf_bcounts, buf_bargs };
	const int lo = block_sparse ? (int)PASS_BS_CLEAR : (int)PASS_CLEAR;
	const int hi = block_sparse ? (int)PASS_COUNT : (int)PASS_BS_CLEAR;
	for (int p = lo; p < hi; p++) {
		if (p == PASS_BS_MARCH && !shader[p].is_valid()) {
			continue; // lazily compiled on first surface_mesh request; see _ensure_bs_march_pipeline()
		}
		const int nbind = !block_sparse ? 8 : (p == PASS_BS_BDISPATCH ? 13 : 12);
		Vector<RD::Uniform> uniforms;
		for (int bnd = 0; bnd < nbind; bnd++) {
			RD::Uniform u;
			u.uniform_type = (bnd == 0) ? RD::UNIFORM_TYPE_UNIFORM_BUFFER : RD::UNIFORM_TYPE_STORAGE_BUFFER;
			u.binding = bnd;
			u.append_id(by_binding[bnd]);
			uniforms.push_back(u);
		}
		{
			RD::Uniform u;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			u.binding = block_sparse ? 13 : 8; // after each path's own (see the includes)
			u.append_id(buf_sdf);
			uniforms.push_back(u);
		}
		if (block_sparse) {
			// Terrain/water field + absorbed-droplet buckets (mpm_block_inc.glsl
			// bindings 14/15). Always bound, even when the field is disabled:
			// the shaders declare them unconditionally.
			const RID absorb_bufs[2] = { buf_absorb_field, buf_absorb_out };
			for (int b = 0; b < 2; b++) {
				RD::Uniform u;
				u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
				u.binding = 14 + b;
				u.append_id(absorb_bufs[b]);
				uniforms.push_back(u);
			}
			// Analytic blob attractors (mpm_block_inc.glsl binding 16). Always
			// bound, with a zeroed header (count 0) when unused.
			RD::Uniform blob;
			blob.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			blob.binding = 16;
			blob.append_id(buf_blob_attractors);
			uniforms.push_back(blob);
		}
		uset[p] = rd->uniform_set_create(uniforms, shader[p], 0);
		ERR_FAIL_COND(uset[p].is_null());
	}

	if (buf_mverts.is_valid() && shader[block_sparse ? PASS_BS_MARCH : PASS_MARCH].is_valid()) {
		Vector<RD::Uniform> m;
		const RID mesh_bufs[3] = { buf_mverts, buf_mnorms, buf_mcount };
		for (int b = 0; b < 3; b++) {
			RD::Uniform u;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			u.binding = b;
			u.append_id(mesh_bufs[b]);
			m.push_back(u);
		}
		uset_mesh = rd->uniform_set_create(m, shader[block_sparse ? PASS_BS_MARCH : PASS_MARCH], 1);
		ERR_FAIL_COND(uset_mesh.is_null());
	}
}

void MPMFluidSolverGPU::rt_build(Ref<MPMFluidSolverGPU> p_self, PackedByteArray p_params, PackedByteArray p_particles, int p_capacity, int p_mm_stride, int p_node_count, int p_tri_budget, bool p_block_sparse, int p_max_blocks, int p_hash_slots, PackedByteArray p_sdf) {
	if (rd == nullptr || !_shaders_ok) {
		return;
	}
	if (local && _submitted) {
		rd->sync(); // don't free buffers with GPU work still in flight
		_submitted = false;
	}
	built.set_to(false);
	_rt_free_buffers();

	capacity = p_capacity;
	mm_stride = MAX(p_mm_stride, 12);
	node_count = p_node_count;
	tri_budget = p_tri_budget;
	block_sparse = p_block_sparse;
	max_blocks = p_max_blocks;
	hash_slots = p_hash_slots;

	{
		MutexLock lock(cache_mtx);
		mm_cache = PackedFloat32Array();
		imp_cache.clear();
		surf_verts_cache = PackedVector3Array();
		surf_norms_cache = PackedVector3Array();
		surf_tris_cache = 0;
	}

	buf_params = rd->uniform_buffer_create(PARAMS_BYTES, p_params);
	buf_particles = rd->storage_buffer_create(p_particles.size(), p_particles);

	PackedByteArray czero;
	czero.resize(MAX_COLLIDERS * FLOATS_PER_COLLIDER * 4);
	memset(czero.ptrw(), 0, czero.size());
	buf_colliders = rd->storage_buffer_create(czero.size(), czero);
	buf_cimp = rd->storage_buffer_create(MAX_COLLIDERS * 4 * sizeof(int32_t));
	buf_sdf = _rt_create_sdf_buffer(rd, p_sdf);

	// Absorption field always needs a valid buffer for bindings 14/15: an
	// all-zero header (disabled) plus one dry dummy cell. The out-bucket buffer
	// is the fixed ABSORB_SLOTS table the G2P pass appends to.
	{
		PackedByteArray absorb_field;
		absorb_field.resize(ABSORB_FIELD_HEADER_BYTES + 2 * sizeof(float));
		memset(absorb_field.ptrw(), 0, absorb_field.size());
		float *af = reinterpret_cast<float *>(absorb_field.ptrw());
		af[12] = 0.0f; // dummy groundY
		af[13] = ABSORB_DRY_SENTINEL; // dummy waterY
		buf_absorb_field = rd->storage_buffer_create(absorb_field.size(), absorb_field);
		absorb_buf_bytes = absorb_field.size();
	}
	{
		PackedByteArray absorb_zero;
		absorb_zero.resize(ABSORB_OUT_BYTES);
		memset(absorb_zero.ptrw(), 0, absorb_zero.size());
		buf_absorb_out = rd->storage_buffer_create(absorb_zero.size(), absorb_zero);
	}
	absorb_enabled = false;

	{
		PackedByteArray blob_zero;
		blob_zero.resize(BLOB_ATTRACTORS_BYTES);
		memset(blob_zero.ptrw(), 0, blob_zero.size());
		buf_blob_attractors = rd->storage_buffer_create(blob_zero.size(), blob_zero);
	}

	{
		PackedByteArray mm_zero;
		mm_zero.resize(capacity * mm_stride * (int)sizeof(float));
		memset(mm_zero.ptrw(), 0, mm_zero.size());
		buf_mm = rd->storage_buffer_create(mm_zero.size(), mm_zero);
	}

	if (block_sparse) {
		// Block pool: max_blocks * 64 cells, contiguous per block.
		const int cells = max_blocks * BCELLS;
		buf_grid_i = rd->storage_buffer_create(cells * 4 * sizeof(int32_t));
		buf_grid_v = rd->storage_buffer_create(cells * 4 * sizeof(float));
		buf_surf = rd->storage_buffer_create(cells * sizeof(int32_t)); // block-indexed density scatter (isosurface)
		buf_bhash = rd->storage_buffer_create(hash_slots * sizeof(uint32_t));
		buf_bhash_val = rd->storage_buffer_create(hash_slots * sizeof(uint32_t));
		buf_bkey = rd->storage_buffer_create(max_blocks * sizeof(uint32_t));
		buf_bcounts = rd->storage_buffer_create(4 * sizeof(uint32_t));
		buf_bargs = rd->storage_buffer_create(4 * sizeof(uint32_t), Span<uint8_t>(), RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
		buf_mverts = rd->storage_buffer_create(tri_budget * 3 * 4 * sizeof(float));
		buf_mnorms = rd->storage_buffer_create(tri_budget * 3 * 4 * sizeof(float));
		PackedByteArray mc;
		mc.resize(2 * sizeof(uint32_t));
		encode_uint32(0, mc.ptrw());
		encode_uint32(tri_budget, mc.ptrw() + 4);
		buf_mcount = rd->storage_buffer_create(mc.size(), mc);
	} else {
		buf_grid_i = rd->storage_buffer_create(node_count * 4 * sizeof(int32_t));
		buf_grid_v = rd->storage_buffer_create(node_count * 4 * sizeof(float));
		buf_surf = rd->storage_buffer_create(node_count * sizeof(float));
		buf_mverts = rd->storage_buffer_create(tri_budget * 3 * 4 * sizeof(float)); // vec4 / vertex
		buf_mnorms = rd->storage_buffer_create(tri_budget * 3 * 4 * sizeof(float));
		PackedByteArray mc;
		mc.resize(2 * sizeof(uint32_t));
		encode_uint32(0, mc.ptrw()); // tri_count
		encode_uint32(tri_budget, mc.ptrw() + 4); // tri_budget
		buf_mcount = rd->storage_buffer_create(mc.size(), mc);
	}

	const uint32_t nodes = block_sparse ? (uint32_t)(max_blocks * BCELLS) : (uint32_t)node_count;
	// A buffer created without data holds whatever its memory held before (a
	// freed scene's meshes, say); start the ones the passes accumulate into at
	// zero.
	rd->buffer_clear(buf_cimp, 0, MAX_COLLIDERS * 4 * sizeof(int32_t));
	rd->buffer_clear(buf_grid_i, 0, nodes * 4 * sizeof(int32_t));
	rd->buffer_clear(buf_grid_v, 0, nodes * 4 * sizeof(float));
	rd->buffer_clear(buf_surf, 0, nodes * sizeof(int32_t));
	if (block_sparse) {
		rd->buffer_clear(buf_bcounts, 0, 4 * sizeof(uint32_t));
		rd->buffer_clear(buf_bargs, 0, 4 * sizeof(uint32_t));
	}

	_rt_rebuild_uniform_sets();
	built.set_to(true);
}

void MPMFluidSolverGPU::rt_set_sdf(Ref<MPMFluidSolverGPU> p_self, PackedByteArray p_sdf) {
	if (rd == nullptr || !built.is_set()) {
		return;
	}
	if (local && _submitted) {
		rd->sync(); // don't free a buffer with GPU work still in flight
		_submitted = false;
	}
	// The uniform sets first: see _rt_free_buffers.
	for (int p = 0; p < PASS_COUNT; p++) {
		if (uset[p].is_valid()) {
			rd->free_rid(uset[p]);
			uset[p] = RID();
		}
	}
	rd->free_rid(buf_sdf);
	buf_sdf = _rt_create_sdf_buffer(rd, p_sdf);
	_rt_rebuild_uniform_sets();
}

void MPMFluidSolverGPU::rt_set_absorb(Ref<MPMFluidSolverGPU> p_self, PackedByteArray p_blob, float p_origin_x, float p_origin_z, float p_cell, int p_grid_w, int p_grid_h, float p_particle_volume) {
	if (rd == nullptr || !built.is_set()) {
		return; // configure() re-applies the stored field after the rebuild
	}
	if (local && _submitted) {
		_local_reap(); // don't touch the buffer while a step is reading it
	}
	if (p_blob.is_empty()) {
		return;
	}
	if (p_blob.size() > absorb_buf_bytes) {
		// The grid grew past the allocation: free the uniform sets first (RD
		// auto-frees a set when a buffer it references is freed), then recreate
		// at the larger size -- a later, smaller field can reuse this buffer.
		for (int p = 0; p < PASS_COUNT; p++) {
			if (uset[p].is_valid()) {
				rd->free_rid(uset[p]);
				uset[p] = RID();
			}
		}
		if (buf_absorb_field.is_valid()) {
			rd->free_rid(buf_absorb_field);
		}
		buf_absorb_field = rd->storage_buffer_create((uint32_t)p_blob.size(), p_blob);
		absorb_buf_bytes = (int)p_blob.size();
		_rt_rebuild_uniform_sets();
	} else {
		rd->buffer_update(buf_absorb_field, 0, (uint32_t)p_blob.size(), p_blob.ptr());
	}
	absorb_origin_x = p_origin_x;
	absorb_origin_z = p_origin_z;
	absorb_cell = MAX(p_cell, 0.05f);
	absorb_grid_w = p_grid_w;
	absorb_grid_h = p_grid_h;
	absorb_particle_volume = MAX(p_particle_volume, 0.0f);
	absorb_enabled = p_grid_w >= 2 && p_grid_h >= 2 && p_particle_volume > 0.0f;
}

void MPMFluidSolverGPU::rt_set_blob_attractors(Ref<MPMFluidSolverGPU> p_self, PackedByteArray p_blob_bytes) {
	if (rd == nullptr || !built.is_set() || !buf_blob_attractors.is_valid()) {
		return; // configure() re-applies the stored blobs after the rebuild
	}
	if (local && _submitted) {
		_local_reap(); // don't touch the buffer while a step is reading it
	}
	if (p_blob_bytes.size() < BLOB_ATTRACTORS_BYTES) {
		return;
	}
	rd->buffer_update(buf_blob_attractors, 0, BLOB_ATTRACTORS_BYTES, p_blob_bytes.ptr());
}

void MPMFluidSolverGPU::rt_step(Ref<MPMFluidSolverGPU> p_self, PackedByteArray p_params, PackedByteArray p_colliders, int p_ncol, int p_pcount, int p_node_count, Vector3i p_grid_dims, int p_substeps, bool p_want_surface, bool p_bench) {
void MPMFluidSolverGPU::rt_step(Ref<MPMFluidSolverGPU> p_self, PackedByteArray p_params, PackedByteArray p_colliders, int p_ncol, int p_pcount, int p_node_count, Vector3i p_grid_dims, int p_substeps, bool p_want_surface, bool p_bench, uint64_t p_serial) {
	if (rd == nullptr || !built.is_set() || p_pcount == 0) {
		return;
	}

	// Read back last frame's GPU timing capture (bench only).
	if (p_bench) {
		const uint32_t n = rd->get_captured_timestamps_count();
		uint64_t a = 0, b = 0;
		for (uint32_t i = 0; i < n; i++) {
			const String nm = rd->get_captured_timestamp_name(i);
			if (nm == "mpm_a") {
				a = rd->get_captured_timestamp_gpu_time(i);
			} else if (nm == "mpm_b") {
				b = rd->get_captured_timestamp_gpu_time(i);
			}
		}
		if (b > a) {
			MutexLock lock(cache_mtx);
			last_step_usec = (b - a) / 1000; // ns -> us
		}
	}

	rd->buffer_update(buf_params, 0, PARAMS_BYTES, p_params.ptr());
	if (p_ncol > 0 && p_colliders.size() > 0) {
		rd->buffer_update(buf_colliders, 0, p_colliders.size(), p_colliders.ptr());
	}
	rd->buffer_clear(buf_cimp, 0, MAX_COLLIDERS * 4 * sizeof(int32_t));
	if (block_sparse && absorb_enabled && p_pcount > 0 && buf_absorb_out.is_valid()) {
		rd->buffer_clear(buf_absorb_out, 0, ABSORB_OUT_BYTES); // this step's absorbed-droplet buckets
	}
	if (p_want_surface) {
		rd->buffer_clear(buf_mcount, 0, sizeof(uint32_t)); // reset tri_count, keep tri_budget
		const uint32_t surf_bytes = block_sparse ? (uint32_t)(max_blocks * BCELLS * sizeof(int32_t)) : (uint32_t)(node_count * sizeof(int32_t));
		rd->buffer_clear(buf_surf, 0, surf_bytes); // reset the density scatter
	}

	const uint32_t ng = groups_for(node_count);
	const uint32_t pg = groups_for(p_pcount);
	const int cells = (p_grid_dims.x - 1) * (p_grid_dims.y - 1) * (p_grid_dims.z - 1);

	// Compile the block-sparse march pipeline on first actual use, not up front --
	// see the note in rt_compile(). Must happen before compute_list_begin(): once
	// recorded, an open compute list can't have its uniform sets freed/rebuilt
	// safely without touching binds already recorded in it.
	if (block_sparse && p_want_surface && !pipeline[PASS_BS_MARCH].is_valid()) {
		if (_ensure_bs_march_pipeline()) {
			_rt_rebuild_uniform_sets();
		}
	}

	if (p_bench) {
		rd->capture_timestamp("mpm_a");
	}

	RD::ComputeListID cl = rd->compute_list_begin();

	if (block_sparse) {
		const uint32_t hg = groups_for(hash_slots);
		auto pass = [&](Pass pp, uint32_t gx) {
			rd->compute_list_bind_compute_pipeline(cl, pipeline[pp]);
			rd->compute_list_bind_uniform_set(cl, uset[pp], 0);
			rd->compute_list_dispatch(cl, gx, 1, 1);
			rd->compute_list_add_barrier(cl);
		};
		auto pass_indirect = [&](Pass pp) {
			rd->compute_list_bind_compute_pipeline(cl, pipeline[pp]);
			rd->compute_list_bind_uniform_set(cl, uset[pp], 0);
			rd->compute_list_dispatch_indirect(cl, buf_bargs, 0);
			rd->compute_list_add_barrier(cl);
		};
		for (int s = 0; s < p_substeps; s++) {
			pass(PASS_BS_CLEAR, hg);
			pass(PASS_BS_BINSERT, pg);
			pass(PASS_BS_BDISPATCH, 1);
			pass_indirect(PASS_BS_CLEARNODES);
			pass(PASS_BS_P2G_MASS, pg);
			pass(PASS_BS_P2G_MOM, pg);
			pass_indirect(PASS_BS_GRID);
			if (p_ncol > 0) {
				pass_indirect(PASS_BS_COUPLE);
			}
			pass(PASS_BS_G2P, pg);
		}
		if (p_want_surface && pipeline[PASS_BS_MARCH].is_valid()) {
			// Re-bin active blocks after G2P so fast-moving water entering fresh blocks is never culled from the isosurface.
			pass(PASS_BS_CLEAR, hg);
			pass(PASS_BS_BINSERT, pg);
			pass(PASS_BS_BDISPATCH, 1);
			pass_indirect(PASS_BS_CLEARNODES);
			pass(PASS_BS_SURFACE, pg);
			rd->compute_list_bind_compute_pipeline(cl, pipeline[PASS_BS_MARCH]);
			rd->compute_list_bind_uniform_set(cl, uset[PASS_BS_MARCH], 0);
			rd->compute_list_bind_uniform_set(cl, uset_mesh, 1);
			rd->compute_list_dispatch_indirect(cl, buf_bargs, 0); // one wg / active block
			rd->compute_list_add_barrier(cl);
		}
		rd->compute_list_bind_compute_pipeline(cl, pipeline[PASS_BS_RENDER]);
		rd->compute_list_bind_uniform_set(cl, uset[PASS_BS_RENDER], 0);
		rd->compute_list_dispatch(cl, pg, 1, 1);
		rd->compute_list_end();

		if (p_bench) {
			rd->capture_timestamp("mpm_b");
		}
		_submitted_ncol = p_ncol;
		_submitted_serial = p_serial;
		_submitted_surface = p_want_surface;
		_submitted_absorb = absorb_enabled;
		if (_submitted_absorb) {
			// Snapshot the grid frame the buckets were keyed in (local reap uses
			// these; the shared path binds them into the async callable below).
			_submitted_absorb_origin_x = absorb_origin_x;
			_submitted_absorb_origin_z = absorb_origin_z;
			_submitted_absorb_cell = absorb_cell;
			_submitted_absorb_grid_w = absorb_grid_w;
			_submitted_absorb_particle_volume = absorb_particle_volume;
		}
		if (local) {
			rd->submit();
			_submitted = true;
			_local_reap();
			return;
		}
		rd->buffer_get_data_async(buf_mm, callable_mp(this, &MPMFluidSolverGPU::rt_on_mm).bind(p_self), 0, capacity * mm_stride * (int)sizeof(float));
		if (p_ncol > 0) {
			rd->buffer_get_data_async(buf_cimp, callable_mp(this, &MPMFluidSolverGPU::rt_on_impulses).bind(p_self, p_ncol, p_serial), 0, p_ncol * 4 * sizeof(int32_t));
		}
		if (_submitted_absorb) {
			// Snapshot the grid frame the buckets were keyed in, so a recentered
			// field between submission and readback can't mis-decode them.
			rd->buffer_get_data_async(buf_absorb_out, callable_mp(this, &MPMFluidSolverGPU::rt_on_absorb).bind(p_self, absorb_origin_x, absorb_origin_z, absorb_cell, absorb_grid_w, absorb_particle_volume));
		}
		if (p_want_surface) {
			const uint32_t est_tris = MIN((uint32_t)tri_budget, (uint32_t)(_last_surf_tris * 3 / 2) + 8192u);
			const uint32_t vbytes = est_tris * 3u * 4u * sizeof(float);
			rd->buffer_get_data_async(buf_mcount, callable_mp(this, &MPMFluidSolverGPU::rt_on_surf_count).bind(p_self), 0, sizeof(uint32_t));
			rd->buffer_get_data_async(buf_mverts, callable_mp(this, &MPMFluidSolverGPU::rt_on_surf_verts).bind(p_self), 0, vbytes);
			rd->buffer_get_data_async(buf_mnorms, callable_mp(this, &MPMFluidSolverGPU::rt_on_surf_norms).bind(p_self), 0, vbytes);
		}
		return;
	}

	for (int s = 0; s < p_substeps; s++) {
		rd->compute_list_bind_compute_pipeline(cl, pipeline[PASS_CLEAR]);
		rd->compute_list_bind_uniform_set(cl, uset[PASS_CLEAR], 0);
		rd->compute_list_dispatch(cl, ng, 1, 1);
		rd->compute_list_add_barrier(cl);

		rd->compute_list_bind_compute_pipeline(cl, pipeline[PASS_P2G_MASS]);
		rd->compute_list_bind_uniform_set(cl, uset[PASS_P2G_MASS], 0);
		rd->compute_list_dispatch(cl, pg, 1, 1);
		rd->compute_list_add_barrier(cl);

		rd->compute_list_bind_compute_pipeline(cl, pipeline[PASS_P2G_MOM]);
		rd->compute_list_bind_uniform_set(cl, uset[PASS_P2G_MOM], 0);
		rd->compute_list_dispatch(cl, pg, 1, 1);
		rd->compute_list_add_barrier(cl);

		rd->compute_list_bind_compute_pipeline(cl, pipeline[PASS_GRID]);
		rd->compute_list_bind_uniform_set(cl, uset[PASS_GRID], 0);
		rd->compute_list_dispatch(cl, ng, 1, 1);
		rd->compute_list_add_barrier(cl);

		if (p_ncol > 0) {
			rd->compute_list_bind_compute_pipeline(cl, pipeline[PASS_COUPLE]);
			rd->compute_list_bind_uniform_set(cl, uset[PASS_COUPLE], 0);
			rd->compute_list_dispatch(cl, ng, 1, 1);
			rd->compute_list_add_barrier(cl);
		}

		rd->compute_list_bind_compute_pipeline(cl, pipeline[PASS_G2P]);
		rd->compute_list_bind_uniform_set(cl, uset[PASS_G2P], 0);
		rd->compute_list_dispatch(cl, pg, 1, 1);
		rd->compute_list_add_barrier(cl);
	}
	if (p_want_surface) {
		rd->compute_list_bind_compute_pipeline(cl, pipeline[PASS_SURFACE]);
		rd->compute_list_bind_uniform_set(cl, uset[PASS_SURFACE], 0);
		rd->compute_list_dispatch(cl, pg, 1, 1);
		rd->compute_list_add_barrier(cl);

		rd->compute_list_bind_compute_pipeline(cl, pipeline[PASS_MARCH]);
		rd->compute_list_bind_uniform_set(cl, uset[PASS_MARCH], 0);
		rd->compute_list_bind_uniform_set(cl, uset_mesh, 1);
		rd->compute_list_dispatch(cl, groups_for(cells), 1, 1);
		rd->compute_list_add_barrier(cl);
	}
	rd->compute_list_bind_compute_pipeline(cl, pipeline[PASS_RENDER]);
	rd->compute_list_bind_uniform_set(cl, uset[PASS_RENDER], 0);
	rd->compute_list_dispatch(cl, pg, 1, 1);
	rd->compute_list_end();

	if (p_bench) {
		rd->capture_timestamp("mpm_b");
	}

	_submitted_ncol = p_ncol;
	_submitted_serial = p_serial;
	_submitted_surface = p_want_surface;
	_submitted_absorb = false; // absorption is block-sparse only

	if (local) {
		// We own the device: run it now and pull results straight back.
		rd->submit();
		_submitted = true;
		_local_reap();
		return;
	}

	// Shared device: async readback. The callbacks land a few frames later on the
	// render thread and refresh the caches; each binds a Ref to us so we survive
	// the wait.
	rd->buffer_get_data_async(buf_mm, callable_mp(this, &MPMFluidSolverGPU::rt_on_mm).bind(p_self), 0, capacity * mm_stride * (int)sizeof(float));
	if (p_ncol > 0) {
		rd->buffer_get_data_async(buf_cimp, callable_mp(this, &MPMFluidSolverGPU::rt_on_impulses).bind(p_self, p_ncol, p_serial), 0, p_ncol * 4 * sizeof(int32_t));
	}
	if (p_want_surface) {
		// Size the vert/normal reads to a padded estimate of last frame's triangle
		// count rather than the full 200k budget (~19 MB) every surface frame. If
		// the count spiked past the estimate, get_surface_mesh() skips one update
		// while _last_surf_tris catches up -- imperceptible at the 20 Hz remesh.
		const uint32_t est_tris = MIN((uint32_t)tri_budget, (uint32_t)(_last_surf_tris * 3 / 2) + 8192u);
		const uint32_t vbytes = est_tris * 3u * 4u * sizeof(float);
		rd->buffer_get_data_async(buf_mcount, callable_mp(this, &MPMFluidSolverGPU::rt_on_surf_count).bind(p_self), 0, sizeof(uint32_t));
		rd->buffer_get_data_async(buf_mverts, callable_mp(this, &MPMFluidSolverGPU::rt_on_surf_verts).bind(p_self), 0, vbytes);
		rd->buffer_get_data_async(buf_mnorms, callable_mp(this, &MPMFluidSolverGPU::rt_on_surf_norms).bind(p_self), 0, vbytes);
	}
}

// Local device only: block on the pending submit, then pull the render buffer,
// collider impulses and (when it ran) the isosurface geometry into the caches.
void MPMFluidSolverGPU::_local_reap() {
	if (!_submitted) {
		return;
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	rd->sync();
	last_step_usec = OS::get_singleton()->get_ticks_usec() - t0;
	_submitted = false;

	MutexLock lock(cache_mtx);

	Vector<uint8_t> mm = rd->buffer_get_data(buf_mm, 0, capacity * mm_stride * (int)sizeof(float));
	mm_cache.resize(capacity * mm_stride);
	if (mm.size() > 0) {
		memcpy(mm_cache.ptrw(), mm.ptr(), MIN((int)mm.size(), (int)(capacity * mm_stride * sizeof(float))));
	}

	imp_cache.clear();
	imp_serial = _submitted_serial;
	if (_submitted_ncol > 0) {
		Vector<uint8_t> raw = rd->buffer_get_data(buf_cimp, 0, _submitted_ncol * 4 * sizeof(int32_t));
		const int32_t *ci = (const int32_t *)raw.ptr();
		for (int i = 0; i < _submitted_ncol; i++) {
			imp_cache.push_back(Vector3(ci[i * 4 + 0], ci[i * 4 + 1], ci[i * 4 + 2]) / IMP_FIXED);
		}
	}

	if (_submitted_surface) {
		Vector<uint8_t> cnt = rd->buffer_get_data(buf_mcount, 0, sizeof(uint32_t));
		const uint32_t tris = (cnt.size() >= (int)sizeof(uint32_t)) ? MIN(decode_uint32(cnt.ptr()), (uint32_t)tri_budget) : 0;
		surf_tris_cache = (int)tris;
		if (tris > 0) {
			const uint32_t verts = tris * 3;
			Vector<uint8_t> vraw = rd->buffer_get_data(buf_mverts, 0, verts * 4 * sizeof(float));
			Vector<uint8_t> nraw = rd->buffer_get_data(buf_mnorms, 0, verts * 4 * sizeof(float));
			const float *vf = (const float *)vraw.ptr();
			const float *nf = (const float *)nraw.ptr();
			surf_verts_cache.resize(verts);
			surf_norms_cache.resize(verts);
			for (uint32_t i = 0; i < verts; i++) {
				surf_verts_cache.write[i] = Vector3(vf[i * 4 + 0], vf[i * 4 + 1], vf[i * 4 + 2]);
				surf_norms_cache.write[i] = Vector3(nf[i * 4 + 0], nf[i * 4 + 1], nf[i * 4 + 2]);
			}
		}
	}

	if (_submitted_absorb) {
		_submitted_absorb = false;
		Vector<uint8_t> raw = rd->buffer_get_data(buf_absorb_out, 0, ABSORB_OUT_BYTES);
		if (!raw.is_empty()) {
			_ingest_absorb(raw.ptr(), raw.size(), _submitted_absorb_origin_x, _submitted_absorb_origin_z, _submitted_absorb_cell, _submitted_absorb_grid_w, _submitted_absorb_particle_volume);
		}
	}
}

void MPMFluidSolverGPU::rt_emit(Ref<MPMFluidSolverGPU> p_self, PackedByteArray p_blob, int p_head_bytes, int p_first_bytes) {
	if (rd == nullptr || !built.is_set() || p_blob.is_empty()) {
		return;
	}
	if (local && _submitted) {
		_local_reap(); // don't write the particle store while a step is reading it
	}
	rd->buffer_update(buf_particles, p_head_bytes, p_first_bytes, p_blob.ptr());
	const int rest = p_blob.size() - p_first_bytes;
	if (rest > 0) {
		rd->buffer_update(buf_particles, 0, rest, p_blob.ptr() + p_first_bytes);
	}
}

void MPMFluidSolverGPU::rt_clear_particles(Ref<MPMFluidSolverGPU> p_self, uint32_t p_bytes) {
	if (rd == nullptr || !built.is_set() || buf_particles.is_null() || p_bytes == 0) {
		return;
	}
	if (local && _submitted) {
		_local_reap(); // don't clear the particle store while a step is reading it
	}
	// Astra: a GPU fill of the written slots, not an upload of a CPU buffer of zeros the size of the store.
	rd->buffer_clear(buf_particles, 0, p_bytes);
}

void MPMFluidSolverGPU::rt_read_positions(Ref<MPMFluidSolverGPU> p_self, int p_count) {
	if (rd == nullptr || !built.is_set() || buf_particles.is_null()) {
		pos_ready.set();
		return;
	}
	if (local && _submitted) {
		_local_reap();
	}
	Vector<uint8_t> raw = rd->buffer_get_data(buf_particles, 0, p_count * FLOATS_PER_PARTICLE * sizeof(float));
	const float *f = (const float *)raw.ptr();
	PackedVector3Array out;
	out.resize(p_count);
	for (int i = 0; i < p_count; i++) {
		const float *o = f + i * FLOATS_PER_PARTICLE;
		out.write[i] = Vector3(o[0], o[1], o[2]);
	}
	{
		MutexLock lock(cache_mtx);
		pos_cache = out;
	}
	pos_ready.set();
}

void MPMFluidSolverGPU::rt_on_mm(const PackedByteArray &p_data, Ref<MPMFluidSolverGPU> p_self) {
	MutexLock lock(cache_mtx);
	mm_cache.resize(capacity * mm_stride);
	const int n = MIN(p_data.size(), (int)(capacity * mm_stride * sizeof(float)));
	if (n > 0) {
		memcpy(mm_cache.ptrw(), p_data.ptr(), n);
	}
}

void MPMFluidSolverGPU::rt_on_impulses(const PackedByteArray &p_data, Ref<MPMFluidSolverGPU> p_self, int p_ncol, uint64_t p_serial) {
	const int32_t *ci = (const int32_t *)p_data.ptr();
	const int have = p_data.size() / (int)sizeof(int32_t);
	MutexLock lock(cache_mtx);
	imp_cache.clear();
	imp_serial = p_serial;
	for (int i = 0; i < p_ncol && i * 4 + 2 < have; i++) {
		imp_cache.push_back(Vector3(ci[i * 4 + 0], ci[i * 4 + 1], ci[i * 4 + 2]) / IMP_FIXED);
	}
}

void MPMFluidSolverGPU::rt_on_surf_count(const PackedByteArray &p_data, Ref<MPMFluidSolverGPU> p_self) {
	if (p_data.size() < (int)sizeof(uint32_t)) {
		return;
	}
	const int tris = (int)MIN(decode_uint32(p_data.ptr()), (uint32_t)tri_budget);
	_last_surf_tris = tris; // render thread only -- sizes next frame's vert/normal reads
	MutexLock lock(cache_mtx);
	surf_tris_cache = tris;
}

void MPMFluidSolverGPU::rt_on_surf_verts(const PackedByteArray &p_data, Ref<MPMFluidSolverGPU> p_self) {
	const float *vf = (const float *)p_data.ptr();
	const int verts = p_data.size() / (4 * (int)sizeof(float));
	PackedVector3Array out;
	out.resize(verts);
	for (int i = 0; i < verts; i++) {
		out.write[i] = Vector3(vf[i * 4 + 0], vf[i * 4 + 1], vf[i * 4 + 2]);
	}
	MutexLock lock(cache_mtx);
	surf_verts_cache = out;
}

void MPMFluidSolverGPU::rt_on_surf_norms(const PackedByteArray &p_data, Ref<MPMFluidSolverGPU> p_self) {
	const float *nf = (const float *)p_data.ptr();
	const int verts = p_data.size() / (4 * (int)sizeof(float));
	PackedVector3Array out;
	out.resize(verts);
	for (int i = 0; i < verts; i++) {
		out.write[i] = Vector3(nf[i * 4 + 0], nf[i * 4 + 1], nf[i * 4 + 2]);
	}
	MutexLock lock(cache_mtx);
	surf_norms_cache = out;
}

// One AbsorbBucket is 8 uints; decode the non-empty ones into 7-float events
// using the grid frame snapshotted at submission time.
void MPMFluidSolverGPU::_ingest_absorb(const uint8_t *p_data, int p_size, float p_origin_x, float p_origin_z, float p_cell, int p_grid_w, float p_particle_volume) {
	if (p_data == nullptr || p_grid_w <= 0) {
		return;
	}
	const int have = p_size / (int)(8 * sizeof(uint32_t));
	const int buckets = MIN(have, (int)ABSORB_SLOTS);
	const uint32_t *words = reinterpret_cast<const uint32_t *>(p_data);
	for (int i = 0; i < buckets; i++) {
		const uint32_t *b = words + i * 8;
		const uint32_t key = b[0];
		const uint32_t count = b[1];
		if (key == 0u || count == 0u) {
			continue;
		}
		const uint32_t idx = key - 1u;
		const int gx = (int)(idx % (uint32_t)p_grid_w);
		const int gz = (int)(idx / (uint32_t)p_grid_w);
		const float inv_v = 1.0f / ((float)count * IMP_FIXED);
		const float inv_y = 1.0f / ((float)count * ABSORB_Y_FIXED);
		absorb_cache.append(p_origin_x + (float)gx * p_cell);
		absorb_cache.append((float)(int32_t)b[4] * inv_y);
		absorb_cache.append(p_origin_z + (float)gz * p_cell);
		absorb_cache.append((float)count * p_particle_volume);
		absorb_cache.append((float)(int32_t)b[2] * inv_v);
		absorb_cache.append((float)(int32_t)b[3] * inv_v);
		absorb_cache.append((float)b[5]);
	}
}

void MPMFluidSolverGPU::rt_on_absorb(const PackedByteArray &p_data, Ref<MPMFluidSolverGPU> p_self, float p_origin_x, float p_origin_z, float p_cell, int p_grid_w, float p_particle_volume) {
	MutexLock lock(cache_mtx);
	_ingest_absorb(p_data.ptr(), p_data.size(), p_origin_x, p_origin_z, p_cell, p_grid_w, p_particle_volume);
}

// Free the pipelines + buffers on the render thread. MPMFluidSolver's destructor
// posts this and then RS::sync()s, so the RIDs are gone before the last Ref
// drops; the object destructor is then a no-op.
void MPMFluidSolverGPU::rt_free(Ref<MPMFluidSolverGPU> p_self) {
	if (rd == nullptr) {
		return;
	}
	if (local && _submitted) {
		rd->sync();
		_submitted = false;
	}
	built.set_to(false);
	_rt_free_buffers();
	for (int i = 0; i < PASS_COUNT; i++) {
		if (pipeline[i].is_valid()) {
			rd->free_rid(pipeline[i]);
			pipeline[i] = RID();
		}
		if (shader[i].is_valid()) {
			rd->free_rid(shader[i]);
			shader[i] = RID();
		}
	}
	_shaders_ok = false;
}

MPMFluidSolverGPU::~MPMFluidSolverGPU() {
#ifdef DEV_ENABLED
	// rt_free() should have run first. If a stale async callback kept us alive
	// past it, everything is already null and there is nothing to do.
	for (int i = 0; i < PASS_COUNT; i++) {
		DEV_ASSERT(shader[i].is_null() && pipeline[i].is_null());
	}
#endif
}

/* ===================================================================== */
/*  MPMFluidSolver -- CPU-side front. Preps payloads, posts render work.   */
/* ===================================================================== */

MPMFluidSolver::MPMFluidSolver() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (rs == nullptr) {
		return;
	}
	gpu.instantiate();
	gpu->rd = rs->get_rendering_device();
	if (gpu->rd == nullptr) {
		// Headless: no main device. Spin up a private local one and drive it
		// synchronously on this thread (the old path -- fine for automated tests,
		// where nothing is being rendered anyway).
		if (!DisplayServer::can_create_rendering_device()) {
			gpu.unref();
			return;
		}
		gpu->rd = rs->create_local_rendering_device();
		if (gpu->rd == nullptr) {
			gpu.unref();
			return;
		}
		gpu->local = true;
	}
	_dispatch(callable_mp(gpu.ptr(), &MPMFluidSolverGPU::rt_compile).bind(gpu));
}

MPMFluidSolver::~MPMFluidSolver() {
	if (gpu.is_valid() && gpu->rd != nullptr) {
		if (gpu->local) {
			gpu->rt_free(gpu);
			memdelete(gpu->rd); // we own the local device
			gpu->rd = nullptr;
		} else {
			RenderingServer *rs = RenderingServer::get_singleton();
			rs->call_on_render_thread(callable_mp(gpu.ptr(), &MPMFluidSolverGPU::rt_free).bind(gpu));
			rs->sync(); // wait for the render thread to run rt_free before we drop our Ref
		}
	}
	// Any in-flight async readback still holds a bound Ref; when it finally fires
	// it finds every RID null and the object destructor no-ops.
	gpu.unref();
}

void MPMFluidSolver::_dispatch(const Callable &p_call) const {
	if (gpu.is_null()) {
		return;
	}
	if (gpu->local) {
		p_call.call(); // run now, on this thread, on the device we own
	} else {
		RenderingServer::get_singleton()->call_on_render_thread(p_call);
	}
}

void MPMFluidSolver::_compute_scales() {
	dx = settings.cell_size > 0.0f ? settings.cell_size : settings.domain.x / (float)settings.grid_res;
	grid_dims = Vector3i(
			settings.grid_res,
			CLAMP((int)Math::round(settings.domain.y / dx), 4, 256),
			CLAMP((int)Math::round(settings.domain.z / dx), 4, 256));
	node_count = grid_dims.x * grid_dims.y * grid_dims.z;

	// Block-sparse fluid path: a 4^3-block pool, sized from the particle target
	// (~N/6/64 full blocks + partial surface/halo blocks -> N/6 is generous). The
	// grid is boundless so there is no box to cap against; overflow degrades
	// gracefully via the probe cap.
	if (settings.material_model == MATERIAL_FLUID) {
		// A compact pool of N particles occupies ~N/512 full 4^3 blocks; a
		// spread-out sheet or a churned splash reaches several times that, and a
		// low particle count still spreads over real area -- so keep a generous
		// floor. block_touch bails cleanly once the pool is full, so over-spread
		// degrades locally instead of collapsing the whole grid -- but "locally"
		// undersold it: the pool resets every substep (not cumulative over a
		// scene's lifetime), so what matters is how many distinct blocks a
		// spray touches at a single instant, not how much ground it's covered
		// -- a stream swept across a wide area touches far more blocks at once
		// than the same particle count held in one spot, and the old N/4+4096
		// estimate (a splash-shaped "N particles over a blob" model) badly
		// undersized that case. 2x + a much bigger floor, still nowhere near
		// the 2^21 hard ceiling.
		const int64_t want = (int64_t)MAX(settings.particle_target, 1) * 2 + 16384;
		max_blocks = (int)CLAMP(want, (int64_t)4096, (int64_t)(1 << 21));
		hash_slots = (int)next_pow2((uint32_t)MAX(max_blocks * 3, 1024));
	} else {
		max_blocks = 0;
		hash_slots = 0;
	}

	const float spacing = dx * 0.5f;
	pmass = MAX(settings.rest_density, 1.0f) * spacing * spacing * spacing;
	_recompute_surface_iso();
}

void MPMFluidSolver::_recompute_surface_iso() {
	const float sp = MAX(dx * 0.5f, 1e-4f);
	const float h = MAX(settings.surface_kernel, dx);
	const float h2 = h * h;
	const float norm = (315.0f / (64.0f * 3.14159265f * Math::pow(h, 9.0f))) * pmass;
	const int R = (int)Math::ceil(h / sp) + 1;
	float ref = 0.0f;
	for (int z = -R; z <= R; z++) {
		for (int y = -R; y <= R; y++) {
			for (int x = -R; x <= R; x++) {
				const float d2 = (float)(x * x + y * y + z * z) * sp * sp;
				if (d2 < h2) {
					const float t = h2 - d2;
					ref += norm * t * t * t;
				}
			}
		}
	}
	surf_iso_density = CLAMP(settings.surface_iso, 0.05f, 0.95f) * MAX(ref, 1.0f);
}

LocalVector<float> MPMFluidSolver::_seed_block(int &r_count) const {
	const float spacing = dx * 0.5f;
	const bool is_dmm = settings.material_model >= MATERIAL_ELASTIC;

	const Vector3 margin = Vector3(dx, dx, dx) * 2.0f;
	const Vector3 center = domain_xform.origin;
	const Vector3 bmin = center - settings.domain * 0.5f + margin;
	const Vector3 bmax = center + settings.domain * 0.5f - margin;

	LocalVector<float> data;
	int idx = 0;

	if (!settings.custom_seed_positions.is_empty()) {
		const int src_n = (int)settings.custom_seed_positions.size();
		const int cap = MIN(src_n, MAX(settings.particle_target, 1));
		data.resize((int64_t)cap * FLOATS_PER_PARTICLE);
		memset(data.ptr(), 0, data.size() * sizeof(float));
		for (int i = 0; i < cap; i++) {
			const Vector3 p = settings.custom_seed_positions[i];
			if (p.x < bmin.x || p.y < bmin.y || p.z < bmin.z || p.x > bmax.x || p.y > bmax.y || p.z > bmax.z) {
				continue;
			}
			float *o = &data[idx * FLOATS_PER_PARTICLE];
			o[0] = p.x;
			o[1] = p.y;
			o[2] = p.z;
			o[3] = settings.rest_density;
			o[15] = _seed_toughness_jitter(idx, is_dmm ? settings.toughness_jitter : 0.0f);
			o[20] = o[25] = o[30] = 1.0f; // deformation gradient F = identity
			o[23] = 1.0f; // alive (f0.w)
			o[27] = 0.0f; // age_sec (f1.w)
			o[31] = 0.0f; // settled_sec (f2.w)
			idx++;
		}
		if (idx > 0) {
			data.resize((int64_t)idx * FLOATS_PER_PARTICLE);
			r_count = idx;
			return data;
		}
		data.clear();
	}

	const Vector3 region = settings.spawn_region.clamp(Vector3(spacing, spacing, spacing), settings.domain - margin * 2.0f);
	const int sx = MAX(1, (int)(region.x / spacing));
	const int sy = MAX(1, (int)(region.y / spacing));
	const int sz = MAX(1, (int)(region.z / spacing));

	const Vector3 local_start = -Vector3(sx - 1, sy - 1, sz - 1) * (spacing * 0.5f);
	const Basis rot_basis = is_dmm ? domain_xform.basis.orthonormalized() : Basis();

	data.resize((int64_t)MIN((int64_t)sx * sy * sz, (int64_t)settings.particle_target) * FLOATS_PER_PARTICLE);
	memset(data.ptr(), 0, data.size() * sizeof(float));
	const int cap = (int)(data.size() / FLOATS_PER_PARTICLE);
	for (int yi = 0; yi < sy && idx < cap; yi++) {
		for (int zi = 0; zi < sz && idx < cap; zi++) {
			for (int xi = 0; xi < sx && idx < cap; xi++) {
				Vector3 local = local_start + Vector3(xi, yi, zi) * spacing;
				if (settings.material_model == MATERIAL_GRANULAR) {
					local.x += (float((yi + zi) & 1) - 0.5f) * spacing * 0.5f;
					local.z += (float(yi & 1) - 0.5f) * spacing * 0.5f;
					local += Vector3(Math::randf() - 0.5f, Math::randf() - 0.5f, Math::randf() - 0.5f) * spacing;
				} else if (is_dmm) {
					local += Vector3(Math::randf() - 0.5f, Math::randf() - 0.5f, Math::randf() - 0.5f) * spacing * 0.05f;
				} else {
					local += Vector3(Math::randf(), Math::randf(), Math::randf()) * spacing * 0.3f;
				}
				const Vector3 p = center + (is_dmm ? rot_basis.xform(local) : local);
				if (is_dmm && (p.x < bmin.x || p.y < bmin.y || p.z < bmin.z || p.x > bmax.x || p.y > bmax.y || p.z > bmax.z)) {
					continue;
				}
				float *o = &data[idx * FLOATS_PER_PARTICLE];
				o[0] = p.x;
				o[1] = p.y;
				o[2] = p.z;
				o[3] = settings.rest_density;
				o[15] = _seed_toughness_jitter(idx, is_dmm ? settings.toughness_jitter : 0.0f);
				o[20] = o[25] = o[30] = 1.0f; // deformation gradient F = identity
				o[23] = 1.0f; // alive (f0.w)
				o[27] = 0.0f; // age_sec (f1.w)
				o[31] = 0.0f; // settled_sec (f2.w)
				idx++;
			}
		}
	}
	if (is_dmm && idx < cap) {
		data.resize((int64_t)idx * FLOATS_PER_PARTICLE);
	}
	r_count = idx;
	return data;
}

void MPMFluidSolver::_pack_params(double p_dt, int p_ncol, PackedByteArray &r_bytes) const {
	r_bytes.resize(PARAMS_BYTES);
	uint8_t *b = r_bytes.ptrw();
	const Vector3 center = domain_xform.origin;
	const Vector3 bmin = center - settings.domain * 0.5f;
	const Vector3 bmax = center + settings.domain * 0.5f;
	const bool uses_dense = (settings.material_model != MATERIAL_FLUID);
	const bool is_dmm = (settings.material_model >= MATERIAL_ELASTIC);
	// Dense/granular/DMM: ORIGIN is the live domain-min corner (the box BC needs it).
	// Block-sparse: ORIGIN is the anchor frozen at configure() (boundless keys).
	const Vector3 origin = uses_dense ? bmin : grid_anchor;
	auto put_f = [&](uint32_t off, float v) { encode_float(v, b + off); };
	auto put_i = [&](uint32_t off, int32_t v) { encode_uint32((uint32_t)v, b + off); };

	put_f(0, settings.gravity.x);
	put_f(4, settings.gravity.y);
	put_f(8, settings.gravity.z);
	put_f(12, (float)p_dt);
	put_f(16, origin.x);
	put_f(20, origin.y);
	put_f(24, origin.z);
	put_f(28, dx);
	put_i(32, grid_dims.x);
	put_i(36, grid_dims.y);
	put_i(40, grid_dims.z);
	put_i(44, pcount);
	put_f(48, settings.rest_density);
	float effective_stiffness = settings.stiffness;
	if (!uses_dense) {
		const double dt_sub = MAX(p_dt, 1e-6);
		const float max_c = (float)(STIFFNESS_CFL_SAFETY * (double)dx / dt_sub);
		const float max_stiffness = (max_c * max_c) * MAX(settings.rest_density, 1.0f) / EOS_GAMMA;
		effective_stiffness = MIN(settings.stiffness, max_stiffness);
		if (effective_stiffness < settings.stiffness - 1.0f) {
			WARN_PRINT_ONCE(vformat("PhysX MPM fluid: mpm_stiffness (%.0f) is unstable at the current particle_size/mpm_substeps -- clamped to %.0f. Raise mpm_substeps, lower mpm_stiffness, or increase particle_size to use the full configured value.", settings.stiffness, max_stiffness));
		}
	}
	put_f(52, effective_stiffness);
	put_f(56, settings.viscosity);
	put_f(60, pmass);
	put_f(64, bmin.x);
	put_f(68, bmin.y);
	put_f(72, bmin.z);
	put_f(76, settings.surface_boost);
	put_f(80, bmax.x);
	put_f(84, bmax.y);
	put_f(88, bmax.z);
	put_f(92, (float)settings.material_model);
	put_f(96, (float)p_ncol);
	put_f(100, settings.collider_friction);
	put_f(104, surf_iso_density);
	put_f(108, settings.surface_kernel);

	if (is_dmm) {
		const float nu = CLAMP(settings.poissons_ratio, 0.05f, 0.46f);
		float E = MAX(settings.youngs_modulus, 100.0f);
		float E_fib = (settings.material_model == MATERIAL_WOOD) ? MAX(settings.fiber_stiffness, 0.0f) : 0.0f;

		const double dt_sub = MAX(p_dt, 1e-6);
		const float max_cp = (float)(SOLID_CFL_SAFETY * (double)dx / dt_sub);
		const float nu_fac = ((1.0f + nu) * (1.0f - 2.0f * nu)) / MAX(1.0f - nu, 0.05f);
		const float max_E = (max_cp * max_cp) * MAX(settings.rest_density, 1.0f) * nu_fac;
		const float E_tot = E + E_fib;
		if (E_tot > max_E && max_E > 100.0f) {
			const float scale = max_E / E_tot;
			WARN_PRINT_ONCE(vformat("PhysX MPM DMM: Young's modulus (%.0f Pa) exceeds explicit P-wave CFL ceiling (%.0f Pa) at current cell_size/substeps -- clamped. Raise mpm_substeps or increase particle_size to use stiffer moduli.", E_tot, max_E));
			E *= scale;
			E_fib *= scale;
		}

		const float mu = E / (2.0f * (1.0f + nu));
		const float lambda = E * nu / ((1.0f + nu) * (1.0f - 2.0f * nu));
		put_f(112, 0.0f);
		put_f(116, 0.0f);
		put_f(120, mu);
		put_f(124, lambda);

		// blockp (0 for dense)
		put_f(128, 0.0f);
		put_f(132, 0.0f);
		put_f(136, 0.0f);
		put_f(140, 0.0f);

		// dmm0: x yield, y fracture, z hardening_or_dmg_rate, w damage_floor
		put_f(144, MAX(settings.yield_stress, 100.0f));
		put_f(148, MAX(settings.fracture_stress, 100.0f));
		put_f(152, (settings.material_model == MATERIAL_METAL) ? MAX(settings.hardening_modulus, 0.0f) : MAX(settings.damage_rate, 0.1f));
		put_f(156, CLAMP(settings.damage_floor, 0.0001f, 0.25f));

		// dmm1: xyz fiber_direction (unit), w E_fib
		const Vector3 fdir = (settings.fiber_direction.length_squared() > 1e-6f) ? settings.fiber_direction.normalized() : Vector3(1.0f, 0.0f, 0.0f);
		put_f(160, fdir.x);
		put_f(164, fdir.y);
		put_f(168, fdir.z);
		put_f(172, E_fib);

		// dmm2: x cross_grain_ratio, y solid_damping, z render_flags, w toughness_jitter
		const int rflags = (settings.orient_particles ? 1 : 0) | (settings.pack_custom_data ? 2 : 0);
		put_f(176, CLAMP(settings.cross_grain_ratio, 0.05f, 1.0f));
		put_f(180, MAX(settings.solid_damping, 0.0f));
		put_f(184, (float)rflags);
		put_f(188, CLAMP(settings.toughness_jitter, 0.0f, 0.45f));
	} else {
		const float sinp = Math::sin(Math::deg_to_rad(CLAMP(settings.granular_friction_deg, 1.0f, 55.0f)));
		const float alpha = Math::sqrt(2.0f / 3.0f) * (2.0f * sinp) / (3.0f - sinp);
		const float E = MAX(settings.granular_hardness, 1.0f);
		const float nu = 0.3f;
		const float mu = E / (2.0f * (1.0f + nu));
		const float lambda = E * nu / ((1.0f + nu) * (1.0f - 2.0f * nu));
		put_f(112, alpha);
		put_f(116, MAX(settings.granular_cohesion, 0.0f));
		put_f(120, mu);
		put_f(124, lambda);

		// blockp (block-sparse fluid path; 0 for dense/granular)
		put_f(128, (float)hash_slots);
		put_f(132, (float)max_blocks);
		put_f(136, 0.0f);
		put_f(140, 0.0f);

		// Zero dmm0..dmm2
		for (uint32_t off = 144; off < PARAMS_BYTES; off += 4) {
			put_f(off, 0.0f);
		}
	}
}

void MPMFluidSolver::_pack_colliders(const LocalVector<SphereCollider> &p_colliders, PackedByteArray &r_bytes) const {
	r_bytes.resize(MAX_COLLIDERS * FLOATS_PER_COLLIDER * 4);
	memset(r_bytes.ptrw(), 0, r_bytes.size());
	uint8_t *b = r_bytes.ptrw();
	const int n = MIN((int)p_colliders.size(), MAX_COLLIDERS);
	for (int i = 0; i < n; i++) {
		const Collider &c = p_colliders[i];
		uint8_t *o = b + i * FLOATS_PER_COLLIDER * 4;
		encode_float(c.position.x, o + 0);
		encode_float(c.position.y, o + 4);
		encode_float(c.position.z, o + 8);
		encode_float((float)c.shape, o + 12);
		Vector3 ext = c.extents;
		if (c.shape == COLLIDER_PLANE) {
			ext = ext.normalized();
		}
		encode_float(ext.x, o + 16);
		encode_float(ext.y, o + 20);
		encode_float(ext.z, o + 24);
		encode_float(c.shape == COLLIDER_BAKED ? c.baked_scale : 0.0f, o + 28);
		encode_float(c.velocity.x, o + 32);
		encode_float(c.velocity.y, o + 36);
		encode_float(c.velocity.z, o + 40);
		encode_float(c.shape == COLLIDER_BAKED ? (float)c.baked_offset : 0.0f, o + 44);
		const Quaternion q = c.rotation.normalized();
		encode_float(q.x, o + 48);
		encode_float(q.y, o + 52);
		encode_float(q.z, o + 56);
		encode_float(q.w, o + 60);
	}
}

void MPMFluidSolver::configure(const Settings &p_settings, const Transform3D &p_xform, bool p_prefill) {
	if (gpu.is_null()) {
		return;
	}
	settings = p_settings;
	if (settings.granular && settings.material_model == MATERIAL_FLUID) {
		settings.material_model = MATERIAL_GRANULAR;
	}
	settings.grid_res = CLAMP(settings.grid_res, 8, 128);
	settings.substeps = CLAMP(settings.substeps, 1, 40);
	domain_xform = p_xform;

	const bool is_dmm = settings.material_model >= MATERIAL_ELASTIC;
	if (settings.material_model == MATERIAL_GRANULAR) {
		settings.substeps = MAX(settings.substeps, 12);
		settings.collider_friction = MAX(settings.collider_friction, 0.85f);
	} else if (is_dmm) {
		settings.substeps = MAX(settings.substeps, 16);
		settings.collider_friction = CLAMP(settings.collider_friction, 0.0f, 1.0f);
	} else {
		// MLS-MPM fluid needs >= 3 substeps to stay stable (the grid-density EOS
		// wants a small enough dt). The old dense box hid a too-low value by
		// clamping runaway particles; the boundless grid does not, so a coupled
		// fluid at 2 substeps sprays across the scene. Floor it.
		settings.substeps = MAX(settings.substeps, 3);
	}

	mm_stride_floats = (is_dmm && settings.pack_custom_data) ? 16 : 12;

	_compute_scales();
	// Block-sparse: freeze the cell-key origin at configure so keys are stable
	// even if the emitter node moves; the boundless grid tracks the fluid.
	grid_anchor = (domain_xform.origin - settings.domain * 0.5f).snappedf(dx);
	write_head = 0;

	PackedByteArray job_particles;
	if (p_prefill) {
		int seeded = 0;
		LocalVector<float> pdata = _seed_block(seeded);
		capacity = MAX(seeded, 1);
		pcount = seeded;
		dirty_slots = capacity;
		if (pdata.size() > 0) {
			job_particles.resize(pdata.size() * sizeof(float));
			memcpy(job_particles.ptrw(), pdata.ptr(), pdata.size() * sizeof(float));
		} else {
			job_particles.resize((int64_t)capacity * FLOATS_PER_PARTICLE * sizeof(float));
			memset(job_particles.ptrw(), 0, job_particles.size());
		}
	} else {
		capacity = MAX(settings.particle_target, 1);
		pcount = 0;
		dirty_slots = 0;
		job_particles.resize((int64_t)capacity * FLOATS_PER_PARTICLE * sizeof(float));
		memset(job_particles.ptrw(), 0, job_particles.size());
	}

	PackedByteArray params;
	_pack_params(1.0 / 60.0 / settings.substeps, 0, params);

	gpu->built.set_to(false);
	const bool bs = (settings.material_model == MATERIAL_FLUID);
	PackedByteArray sdf_blob = _build_combined_sdf();
	_dispatch(callable_mp(gpu.ptr(), &MPMFluidSolverGPU::rt_build).bind(gpu, params, job_particles, capacity, mm_stride_floats, node_count, (int)TRI_BUDGET, bs, max_blocks, hash_slots, sdf_blob));
	if (has_absorb_field) {
		// rt_build recreated the field as a disabled dummy; restore the last
		// uploaded field on the same render-thread queue.
		_dispatch(callable_mp(gpu.ptr(), &MPMFluidSolverGPU::rt_set_absorb).bind(gpu, absorb_field_blob, absorb_field_origin_x, absorb_field_origin_z, absorb_field_cell, absorb_field_grid_w, absorb_field_grid_h, get_particle_volume()));
	}
	if (has_blob_attractors && !blob_attractors_blob.is_empty()) {
		// Same for the attractors: rt_build zeroed the buffer (count 0).
		_dispatch(callable_mp(gpu.ptr(), &MPMFluidSolverGPU::rt_set_blob_attractors).bind(gpu, blob_attractors_blob));
	}
}

void MPMFluidSolver::emit(const LocalVector<EmittedParticle> &p_new) {
	if (!is_available() || p_new.is_empty() || capacity == 0) {
		return;
	}
	const int n = MIN((int)p_new.size(), capacity);

	LocalVector<float> blob;
	blob.resize((int64_t)n * FLOATS_PER_PARTICLE);
	memset(blob.ptr(), 0, blob.size() * sizeof(float));
	for (int i = 0; i < n; i++) {
		float *o = &blob[i * FLOATS_PER_PARTICLE];
		o[0] = p_new[i].position.x;
		o[1] = p_new[i].position.y;
		o[2] = p_new[i].position.z;
		o[3] = settings.rest_density;
		o[4] = p_new[i].velocity.x;
		o[5] = p_new[i].velocity.y;
		o[6] = p_new[i].velocity.z;
		o[15] = _seed_toughness_jitter(i, (settings.material_model >= MATERIAL_ELASTIC) ? settings.toughness_jitter : 0.0f);
		o[20] = o[25] = o[30] = 1.0f;
		o[23] = 1.0f; // alive (f0.w)
		o[27] = 0.0f; // age_sec (f1.w)
		o[31] = 0.0f; // settled_sec (f2.w)
	}

	const int stride = FLOATS_PER_PARTICLE * (int)sizeof(float);
	const int first = MIN(n, capacity - write_head); // fits before wrapping

	PackedByteArray bytes;
	bytes.resize(n * stride);
	memcpy(bytes.ptrw(), blob.ptr(), bytes.size());
	_dispatch(callable_mp(gpu.ptr(), &MPMFluidSolverGPU::rt_emit).bind(gpu, bytes, write_head * stride, first * stride));

	dirty_slots = (write_head + n > capacity) ? capacity : MAX(dirty_slots, write_head + n);
	write_head = (write_head + n) % capacity;
	pcount = MIN(pcount + n, capacity);
}

void MPMFluidSolver::clear_particles() {
	write_head = 0;
	pcount = 0;
	if (!has_device() || capacity <= 0) {
		return;
	}
	// Only what was written since the last clear; nothing at all for an empty store (a pooled burst cleared twice).
	const int slots = MIN(dirty_slots, capacity);
	dirty_slots = 0;
	last_clear_bytes = (uint64_t)slots * FLOATS_PER_PARTICLE * sizeof(float);
	if (slots <= 0) {
		return;
	}
	_dispatch(callable_mp(gpu.ptr(), &MPMFluidSolverGPU::rt_clear_particles).bind(gpu, (uint32_t)last_clear_bytes));
}

int MPMFluidSolver::get_baked_field(const Ref<Texture3D> &p_texture, float p_voxel, Vector3i &r_size, bool &r_hollow) {
	if (p_texture.is_null() || gpu.is_null()) {
		return -1;
	}
	const ObjectID id = p_texture->get_instance_id();
	if (const BakedField *known = baked_fields.getptr(id)) {
		r_size = known->size;
		r_hollow = known->hollow;
		return known->offset;
	}

	BakedField field; // Remembered even when it can't be used, so it's only read back once.
	const Vector<Ref<Image>> slices = p_texture->get_data();
	const int depth = slices.size();
	const int width = depth > 0 && slices[0].is_valid() ? slices[0]->get_width() : 0;
	const int height = depth > 0 && slices[0].is_valid() ? slices[0]->get_height() : 0;
	const int64_t voxels = (int64_t)width * height * depth;
	const int64_t head = baked_voxels.size() / (int64_t)sizeof(float);
	// A collider holds the start as a float, exact up to 2^24.
	if (voxels == 0) {
		ERR_PRINT("MPM fluid: a baked collider's texture has no data.");
	} else if (head + 3 > (1 << 24) || voxels > (1 << 26)) {
		ERR_PRINT("MPM fluid: too many baked collider voxels. Lower the GPUParticlesCollisionSDF3D resolution.");
	} else {
		baked_voxels.resize((head + 3 + voxels) * sizeof(float));
		float *out = reinterpret_cast<float *>(baked_voxels.ptrw()) + head;
		*out++ = (float)width;
		*out++ = (float)height;
		*out++ = (float)depth;
		float *grid = out;
		bool valid = true;
		for (int z = 0; z < depth && valid; z++) {
			Ref<Image> slice = slices[z]->duplicate();
			if (slice->is_compressed()) {
				slice->decompress();
			}
			slice->convert(Image::FORMAT_RF);
			valid = slice->get_width() == width && slice->get_height() == height;
			if (valid) {
				memcpy(out, slice->ptr(), width * height * sizeof(float));
				out += width * height;
			}
		}
		if (valid) {
			field.hollow = !_fill_enclosed_voxels(grid, Vector3i(width, height, depth), p_voxel);
			field.offset = (int)head;
			field.size = Vector3i(width, height, depth);
			_upload_combined_sdf();
		} else {
			baked_voxels.resize(head * sizeof(float));
			ERR_PRINT("MPM fluid: a baked collider's slices differ in size.");
		}
	}
	baked_fields[id] = field;
	r_size = field.size;
	r_hollow = field.hollow;
	return field.offset;
}

PackedByteArray MPMFluidSolver::_build_combined_sdf() {
	const int baked_floats = baked_voxels.size() / (int)sizeof(float);
	if (has_custom_sdf && !custom_sdf_voxels.is_empty()) {
		custom_sdf_collider.baked_offset = baked_floats;
		PackedByteArray combined;
		combined.resize(baked_voxels.size() + custom_sdf_voxels.size());
		if (!baked_voxels.is_empty()) {
			memcpy(combined.ptrw(), baked_voxels.ptr(), baked_voxels.size());
		}
		memcpy(combined.ptrw() + baked_voxels.size(), custom_sdf_voxels.ptr(), custom_sdf_voxels.size());
		return combined;
	}
	return baked_voxels;
}

void MPMFluidSolver::_upload_combined_sdf() {
	if (gpu.is_null() || !is_available()) {
		return;
	}
	PackedByteArray combined = _build_combined_sdf();
	_dispatch(callable_mp(gpu.ptr(), &MPMFluidSolverGPU::rt_set_sdf).bind(gpu, combined));
}

void MPMFluidSolver::set_custom_sdf_field(const Transform3D &p_box_xform, const Vector3 &p_half_extents, const Vector3i &p_grid_size, const PackedFloat32Array &p_sdf_values, float p_scale) {
	if (p_grid_size.x <= 1 || p_grid_size.y <= 1 || p_grid_size.z <= 1) {
		ERR_PRINT("MPMFluidSolver: custom SDF grid dimensions must be >= 2.");
		return;
	}
	const int64_t expected = (int64_t)p_grid_size.x * p_grid_size.y * p_grid_size.z;
	if (p_sdf_values.size() != expected) {
		ERR_PRINT(vformat("MPMFluidSolver: custom SDF expected %d floats (%s), got %d.", expected, p_grid_size, p_sdf_values.size()));
		return;
	}
	custom_sdf_voxels.resize((3 + expected) * sizeof(float));
	float *w = reinterpret_cast<float *>(custom_sdf_voxels.ptrw());
	w[0] = (float)p_grid_size.x;
	w[1] = (float)p_grid_size.y;
	w[2] = (float)p_grid_size.z;
	memcpy(w + 3, p_sdf_values.ptr(), expected * sizeof(float));

	custom_sdf_collider = Collider();
	custom_sdf_collider.shape = COLLIDER_BAKED;
	custom_sdf_collider.position = p_box_xform.origin;
	custom_sdf_collider.rotation = p_box_xform.basis.get_rotation_quaternion();
	custom_sdf_collider.extents = p_half_extents.maxf(0.05f);
	custom_sdf_collider.baked_scale = p_scale;
	has_custom_sdf = true;
	_upload_combined_sdf();
}

void MPMFluidSolver::clear_custom_sdf_field() {
	if (!has_custom_sdf) {
		return;
	}
	has_custom_sdf = false;
	custom_sdf_voxels.clear();
	_upload_combined_sdf();
}

void MPMFluidSolver::set_water_absorption_field(const Vector2 &p_origin_xz, float p_cell_size, const Vector2i &p_grid_size, const PackedFloat32Array &p_ground_water_xy, float p_contact_margin, float p_settle_speed, float p_settle_time, float p_dry_height) {
	const int gw = p_grid_size.x;
	const int gh = p_grid_size.y;
	if (gw < 2 || gh < 2) {
		ERR_PRINT("MPMFluidSolver: the absorption field grid must be at least 2x2 cells.");
		return;
	}
	const int64_t cells = (int64_t)gw * gh;
	if (p_ground_water_xy.size() < cells * 2) {
		ERR_PRINT(vformat("MPMFluidSolver: absorption field needs at least %d floats (%dx%d, groundY/waterY), got %d.", cells * 2, gw, gh, p_ground_water_xy.size()));
		return;
	}
	const float cell = MAX(p_cell_size, 0.05f);
	PackedByteArray blob;
	blob.resize(ABSORB_FIELD_HEADER_BYTES + cells * 2 * (int64_t)sizeof(float));
	memset(blob.ptrw(), 0, blob.size());
	float *b = reinterpret_cast<float *>(blob.ptrw());
	b[0] = p_origin_xz.x; // originX
	b[1] = p_origin_xz.y; // originZ
	b[2] = cell; // cellSize
	b[3] = 1.0f; // enabled
	b[4] = MAX(p_contact_margin, 0.0f);
	b[5] = MAX(p_settle_speed, 0.001f);
	b[6] = MAX(p_settle_time, 0.01f);
	b[7] = MAX(p_dry_height, 0.0f);
	int32_t *dims = reinterpret_cast<int32_t *>(b + 8);
	dims[0] = gw;
	dims[1] = gh;
	memcpy(b + 12, p_ground_water_xy.ptr(), cells * 2 * sizeof(float));

	absorb_field_blob = blob;
	absorb_field_origin_x = p_origin_xz.x;
	absorb_field_origin_z = p_origin_xz.y;
	absorb_field_cell = cell;
	absorb_field_grid_w = gw;
	absorb_field_grid_h = gh;
	has_absorb_field = true;

	if (gpu.is_valid() && has_device()) {
		_dispatch(callable_mp(gpu.ptr(), &MPMFluidSolverGPU::rt_set_absorb).bind(gpu, blob, absorb_field_origin_x, absorb_field_origin_z, cell, gw, gh, get_particle_volume()));
	}
}

void MPMFluidSolver::clear_water_absorption_field() {
	has_absorb_field = false;
	absorb_field_blob.clear();
	absorb_field_origin_x = 0.0f;
	absorb_field_origin_z = 0.0f;
	absorb_field_cell = 0.05f;
	absorb_field_grid_w = 0;
	absorb_field_grid_h = 0;
	if (!gpu.is_valid() || !has_device()) {
		return;
	}
	PackedByteArray blob;
	blob.resize(ABSORB_FIELD_HEADER_BYTES + 2 * sizeof(float));
	memset(blob.ptrw(), 0, blob.size());
	float *b = reinterpret_cast<float *>(blob.ptrw());
	b[12] = 0.0f; // dummy groundY
	b[13] = ABSORB_DRY_SENTINEL; // dummy waterY
	_dispatch(callable_mp(gpu.ptr(), &MPMFluidSolverGPU::rt_set_absorb).bind(gpu, blob, 0.0f, 0.0f, 0.05f, 0, 0, 0.0f));
}

void MPMFluidSolver::set_blob_attractors(const PackedFloat32Array &p_packed_blobs) {
	const int count = MIN((int)(p_packed_blobs.size() / 8), MAX_BLOB_ATTRACTORS);
	PackedByteArray blob;
	blob.resize(BLOB_ATTRACTORS_BYTES);
	memset(blob.ptrw(), 0, blob.size());
	uint8_t *b = blob.ptrw();
	int32_t *meta = reinterpret_cast<int32_t *>(b);
	meta[0] = count;
	float *centers = reinterpret_cast<float *>(b + 16);
	float *vels = reinterpret_cast<float *>(b + 16 + 32 * 4 * (int)sizeof(float));
	for (int i = 0; i < count; i++) {
		const float *src = &p_packed_blobs[i * 8];
		centers[i * 4 + 0] = src[0]; // cx
		centers[i * 4 + 1] = src[1]; // cy
		centers[i * 4 + 2] = src[2]; // cz
		centers[i * 4 + 3] = src[3]; // radius
		vels[i * 4 + 0] = src[4]; // vx
		vels[i * 4 + 1] = src[5]; // vy
		vels[i * 4 + 2] = src[6]; // vz
		vels[i * 4 + 3] = src[7]; // pullStrength
	}

	blob_attractors_blob = blob;
	has_blob_attractors = true;

	if (gpu.is_valid() && has_device()) {
		_dispatch(callable_mp(gpu.ptr(), &MPMFluidSolverGPU::rt_set_blob_attractors).bind(gpu, blob));
	}
}

void MPMFluidSolver::clear_blob_attractors() {
	has_blob_attractors = false;
	blob_attractors_blob.clear();
	if (!gpu.is_valid() || !has_device()) {
		return;
	}
	PackedByteArray blob;
	blob.resize(BLOB_ATTRACTORS_BYTES);
	memset(blob.ptrw(), 0, blob.size());
	_dispatch(callable_mp(gpu.ptr(), &MPMFluidSolverGPU::rt_set_blob_attractors).bind(gpu, blob));
}

PackedFloat32Array MPMFluidSolver::consume_absorbed_water_events() {
	PackedFloat32Array out;
	if (gpu.is_null()) {
		return out;
	}
	MutexLock lock(gpu->cache_mtx);
	out = gpu->absorb_cache;
	gpu->absorb_cache.clear();
	return out;
}

void MPMFluidSolver::set_domain_transform(const Transform3D &p_xform) {
	domain_xform = p_xform;
}

uint64_t MPMFluidSolver::step(double p_delta, const LocalVector<SphereCollider> &p_colliders, LocalVector<Vector3> *r_impulses, bool p_want_surface, bool p_async, uint64_t *r_impulse_serial) {
	if (!is_available() || pcount == 0 || p_delta <= 0.0) {
		return 0;
	}
	if (unlikely(OS::get_singleton()->has_environment("MPM_PROFILE"))) {
		WARN_PRINT_ONCE("MPM_PROFILE: per-pass timing is unavailable on the shared RenderingDevice (needs submit/sync).");
		return 0;
	}

	const int ncol = MIN((int)p_colliders.size(), MAX_COLLIDERS);
	const bool bench = OS::get_singleton()->has_environment("MPM_BENCH");

	PackedByteArray params;
	_pack_params(p_delta / (double)settings.substeps, ncol, params);
	PackedByteArray cdata;
	if (ncol > 0) {
		_pack_colliders(p_colliders, cdata);
	}

	// Hand back the reaped impulses and consume them: each readback carries one
	// step's accumulated reaction and must be applied exactly once. Frames where
	// no readback has landed yet apply nothing (rather than re-applying a stale
	// batch, which double-counts momentum and diverges a buoyancy spring).
	if (r_impulses != nullptr) {
		MutexLock lock(gpu->cache_mtx);
		*r_impulses = gpu->imp_cache;
		gpu->imp_cache.clear();
		if (r_impulse_serial != nullptr) {
			*r_impulse_serial = gpu->imp_serial;
		}
	}

	step_serial++;
	_dispatch(callable_mp(gpu.ptr(), &MPMFluidSolverGPU::rt_step).bind(gpu, params, cdata, ncol, pcount, node_count, grid_dims, settings.substeps, p_want_surface, bench, step_serial));
	return step_serial;
}

double MPMFluidSolver::get_last_step_msec() const {
	if (gpu.is_null()) {
		return 0.0;
	}
	MutexLock lock(gpu->cache_mtx);
	return gpu->last_step_usec / 1000.0;
}

PackedFloat32Array MPMFluidSolver::get_multimesh_buffer() const {
	if (gpu.is_null()) {
		return PackedFloat32Array();
	}
	MutexLock lock(gpu->cache_mtx);
	return gpu->mm_cache;
}

PackedVector3Array MPMFluidSolver::get_positions() const {
	PackedVector3Array out;
	if (!is_available() || pcount == 0) {
		return out;
	}
	gpu->pos_ready.clear();
	_dispatch(callable_mp(gpu.ptr(), &MPMFluidSolverGPU::rt_read_positions).bind(gpu, pcount));
	if (!gpu->local) {
		RenderingServer::get_singleton()->sync(); // wait for the render thread to fill pos_cache
	}
	MutexLock lock(gpu->cache_mtx);
	return gpu->pos_cache;
}

int MPMFluidSolver::get_surface_mesh(PackedVector3Array &r_vertices, PackedVector3Array &r_normals) const {
	// Astra: the arrays are not cleared first, so a caller that keeps them between calls reuses their memory; only
	// the first `returned * 3` entries are valid (none when 0 is returned).
	if (gpu.is_null()) {
		return 0;
	}
	MutexLock lock(gpu->cache_mtx);
	const int tris = gpu->surf_tris_cache;
	const int verts = tris * 3;
	if (tris <= 0 || gpu->surf_verts_cache.size() < verts || gpu->surf_norms_cache.size() < verts) {
		return 0;
	}
	r_vertices.resize(verts);
	r_normals.resize(verts);
	memcpy(r_vertices.ptrw(), gpu->surf_verts_cache.ptr(), verts * sizeof(Vector3));
	memcpy(r_normals.ptrw(), gpu->surf_norms_cache.ptr(), verts * sizeof(Vector3));
	return tris;
}
