// Shared definitions for the BLOCK-SPARSE MLS-MPM fluid path (mpm_bs_*.glsl).
//
// The grid is divided into BLK^3 blocks. Only blocks the fluid touches are
// allocated: a particle registers the <=8 blocks its 27-cell transfer stencil
// spans (hash the block coord, open addressing), and the node passes iterate the
// compacted active-block list via indirect dispatch. Within a block, cell
// addressing is contiguous arithmetic -- coalesced, cache-friendly -- so the
// per-particle P2G/G2P cost stays close to the dense path while the grid follows
// the fluid instead of a fixed box.
//
// This path is fluid only. Granular keeps the dense mpm_*.glsl passes untouched.

#define FIXED 8388608.0
#define IMP_FIXED 1024.0
#define ABSORB_Y_FIXED 64.0
#define SURF_FIXED 256.0
#define GROUP 64
#define GAMMA 7.0
#define MAX_COLLIDERS 32
#define HASH_EMPTY 0xffffffffu
#define PROBE_MAX 48u

#define BLK 4 // block edge in cells
#define BCELLS 64 // BLK^3

struct Particle {
	vec4 x_d;
	vec4 v;
	vec4 c0;
	vec4 c1;
	vec4 c2;
	vec4 f0;
	vec4 f1;
	vec4 f2;
};

struct Collider {
	vec4 c0;
	vec4 c1;
	vec4 c2;
	vec4 c3;
};

layout(set = 0, binding = 0, std140) uniform Params {
	vec4 gravity_dt; // xyz gravity, w dt
	vec4 origin_dx; // xyz grid anchor (world, frozen at configure), w cell size
	ivec4 res_count; // xyz box cell count (M-b1 box BC), w particle count
	vec4 fluid; // x rest_density, y stiffness, z viscosity, w particle_mass
	vec4 bmin; // xyz domain min (world), w = surface mass boost
	vec4 bmax; // xyz domain max (world), w unused (fluid only)
	vec4 extra; // x collider count, y collider friction, z surface iso density, w surface kernel
	vec4 gran; // unused on this path
	vec4 blockp; // x = hash slot count (pow2), y = block-pool capacity (MAX_BLOCKS)
	vec4 dmm0; // unused on block-sparse fluid path; keeps 192-byte UBO parity
	vec4 dmm1;
	vec4 dmm2;
};

layout(set = 0, binding = 1, std430) restrict buffer Particles {
	Particle particles[];
};
layout(set = 0, binding = 2, std430) restrict buffer GridAcc {
	int grid_i[];
}; // 4 ints / cell: mass, mom.xyz -- indexed (blockslot*64 + celllin)
layout(set = 0, binding = 3, std430) restrict buffer GridVel {
	vec4 grid_v[];
}; // xyz vel, w mass -- same index
layout(set = 0, binding = 4, std430) restrict buffer Colliders {
	Collider colliders[];
};
layout(set = 0, binding = 5, std430) restrict buffer ColliderImp {
	int cimp[];
};
layout(set = 0, binding = 6, std430) restrict buffer MMData {
	float mm[];
};
layout(set = 0, binding = 7, std430) restrict buffer SurfaceField {
	int surf_i[];
};
layout(set = 0, binding = 8, std430) restrict buffer BHashKey {
	uint bhash[];
}; // block key, HASH_EMPTY = free
layout(set = 0, binding = 9, std430) restrict buffer BHashVal {
	uint bhash_val[];
}; // -> block-pool slot
layout(set = 0, binding = 10, std430) restrict buffer BKey {
	uint bkey[];
}; // block key per pool slot
layout(set = 0, binding = 11, std430) restrict buffer BCounts {
	uint bcounts[];
}; // [0] active blocks
layout(set = 0, binding = 13, std430) restrict readonly buffer SDFVoxels {
	float sdf_voxels[];
}; // every baked collider's grid (see collider_baked)

// Terrain + water height field shared with the water sim (DynamicWaterSimulation
// pools / terrain). Vertex-aligned: cell (gx, gz) sits at origin + gx, gz * cell.
layout(set = 0, binding = 14, std430) restrict readonly buffer AbsorbField {
	vec4 absorb_meta0; // x: originX, y: originZ, z: cellSize, w: enabled (> 0.5)
	vec4 absorb_meta1; // x: contactMarginM, y: settleSpeedMps, z: settleTimeSec, w: dryHeightM
	ivec4 absorb_dims; // x: gridW, y: gridH, z: unused, w: unused
	vec2 absorb_heights[]; // length gridW * gridH, row-major [gz * gridW + gx], .x = groundY, .y = waterY (<= -1e9 means dry)
};

// Absorbed-droplet event buckets, one pass per substep (cleared by the host).
// Open-addressed by cell key; each bucket sums the droplets that ended in it.
#define ABSORB_SLOTS 256u
struct AbsorbBucket {
	uint key; // 0 = free; else uint(gz) * uint(gridW) + uint(gx) + 1u
	uint count;
	int sum_vx_fp; // IMP_FIXED * vel.x
	int sum_vz_fp; // IMP_FIXED * vel.z
	int sum_y_fp; // IMP_FIXED * absorbY
	uint flags; // bit 0 (1u) = pool surface contact, bit 1 (2u) = dry settle
	uint _pad0;
	uint _pad1;
};
layout(set = 0, binding = 15, std430) coherent buffer AbsorbOut {
	AbsorbBucket absorb_buckets[];
};

// GPU MPM blob attractors: per-substep cohesion field steering droplets into
// (and along) user-authored blob volumes.
#define MAX_BLOB_ATTRACTORS 32
layout(set = 0, binding = 16, std430) restrict readonly buffer BlobAttractors {
	ivec4 blob_meta; // x = active attractor count (0..32)
	vec4 blob_centers[MAX_BLOB_ATTRACTORS]; // xyz = world center, w = radius_m
	vec4 blob_vels[MAX_BLOB_ATTRACTORS]; // xyz = desired vel, w = spring strength
};

#define DT (gravity_dt.w)
#define GRAV (gravity_dt.xyz)
#define ORIGIN (origin_dx.xyz)
#define DX (origin_dx.w)
#define RES (res_count.xyz)
#define PCOUNT (res_count.w)
#define RHO0 (fluid.x)
#define STIFF (fluid.y)
#define VISC (fluid.z)
#define PMASS (fluid.w)
#define NCOL (int(extra.x))
#define CFRIC (extra.y)
#define HASHN (uint(blockp.x))
#define HMASK (uint(blockp.x) - 1u)
#define MAXB (uint(blockp.y))

// --- quadratic B-spline transfer ---

vec3 bspline(float fx) {
	vec3 w;
	w.x = 0.5 * (1.5 - fx) * (1.5 - fx);
	w.y = 0.75 - (fx - 1.0) * (fx - 1.0);
	w.z = 0.5 * (fx - 0.5) * (fx - 0.5);
	return w;
}

void grid_local(vec3 x, out ivec3 base, out vec3 fx) {
	vec3 gp = (x - ORIGIN) / DX;
	base = ivec3(floor(gp - 0.5));
	fx = gp - vec3(base);
}

// --- block hash ---

// Block coords biased by +512 -> unsigned key, 10 bits/axis (+-512 blocks =
// +-2048 cells, boundless within fp range).
uint pack_block(ivec3 bc) {
	uvec3 u = uvec3(bc + 512);
	return u.x | (u.y << 10) | (u.z << 20);
}

ivec3 unpack_block(uint k) {
	return ivec3(int(k & 1023u), int((k >> 10) & 1023u), int((k >> 20) & 1023u)) - 512;
}

uint hash_u32(uint k) {
	k ^= k >> 16;
	k *= 0x7feb352du;
	k ^= k >> 15;
	k *= 0x846ca68bu;
	k ^= k >> 16;
	return k;
}

// --- terrain / water absorption field ---

// Sample the height field at a world xz. Returns false when disabled or when xz
// is outside the field. groundY is the bilinear terrain height, slopeXZ its
// central-difference gradient, waterY the wet-corner-weighted pool surface
// (-1e20 when every probed corner is dry).
bool sample_absorb_field(vec2 xz, out float groundY, out float waterY, out vec2 slopeXZ) {
	groundY = 0.0;
	waterY = -1e20;
	slopeXZ = vec2(0.0);

	int gw = absorb_dims.x;
	int gh = absorb_dims.y;
	if (absorb_meta0.w <= 0.5 || gw < 2 || gh < 2) {
		return false;
	}
	float cell = max(absorb_meta0.z, 0.05);
	vec2 gp = (xz - absorb_meta0.xy) / cell;
	if (gp.x < 0.0 || gp.y < 0.0 || gp.x > float(gw - 1) || gp.y > float(gh - 1)) {
		return false;
	}

	ivec2 c0 = min(ivec2(floor(gp)), ivec2(gw - 2, gh - 2));
	vec2 f = clamp(gp - vec2(c0), 0.0, 1.0);
	int i00 = c0.y * gw + c0.x;
	int i10 = i00 + 1;
	int i01 = i00 + gw;
	int i11 = i01 + 1;

	groundY = mix(mix(absorb_heights[i00].x, absorb_heights[i10].x, f.x),
			mix(absorb_heights[i01].x, absorb_heights[i11].x, f.x), f.y);

	// Central difference at the nearest node, clamped inside the grid.
	ivec2 n = min(ivec2(floor(gp)), ivec2(gw - 1, gh - 1));
	int xm = max(n.x - 1, 0);
	int xp = min(n.x + 1, gw - 1);
	int zm = max(n.y - 1, 0);
	int zp = min(n.y + 1, gh - 1);
	slopeXZ.x = (absorb_heights[n.y * gw + xp].x - absorb_heights[n.y * gw + xm].x) / (float(xp - xm) * cell);
	slopeXZ.y = (absorb_heights[zp * gw + n.x].x - absorb_heights[zm * gw + n.x].x) / (float(zp - zm) * cell);

	// Only average the wet corners: a dry sentinel must never drag the surface
	// down. Weights are the plain bilinear ones.
	float w00 = (1.0 - f.x) * (1.0 - f.y);
	float w10 = f.x * (1.0 - f.y);
	float w01 = (1.0 - f.x) * f.y;
	float w11 = f.x * f.y;
	float wet_sum = 0.0;
	float wet_weight = 0.0;
	float y00 = absorb_heights[i00].y;
	float y10 = absorb_heights[i10].y;
	float y01 = absorb_heights[i01].y;
	float y11 = absorb_heights[i11].y;
	if (y00 > -1e9) {
		wet_sum += y00 * w00;
		wet_weight += w00;
	}
	if (y10 > -1e9) {
		wet_sum += y10 * w10;
		wet_weight += w10;
	}
	if (y01 > -1e9) {
		wet_sum += y01 * w01;
		wet_weight += w01;
	}
	if (y11 > -1e9) {
		wet_sum += y11 * w11;
		wet_weight += w11;
	}
	waterY = wet_weight > 1e-4 ? wet_sum / wet_weight : -1e20;
	return true;
}

// Accumulate one absorbed droplet into the bucket for its field cell.
void record_absorb(ivec2 cell, uint gridW, uint gridH, float absorbY, vec3 vel, uint hitFlag) {
	if (gridW < 1u || gridH < 1u) {
		return;
	}
	ivec2 cc = clamp(cell, ivec2(0), ivec2(int(gridW) - 1, int(gridH) - 1));
	uint key = uint(cc.y) * gridW + uint(cc.x) + 1u;
	uint h = hash_u32(key) & (ABSORB_SLOTS - 1u);
	for (uint t = 0u; t < PROBE_MAX; t++) {
		uint prev = atomicCompSwap(absorb_buckets[h].key, 0u, key);
		if (prev == 0u || prev == key) {
			// Clamp each contribution so summed ints stay far from 2^31.
			atomicAdd(absorb_buckets[h].count, 1u);
			atomicAdd(absorb_buckets[h].sum_vx_fp, int(clamp(vel.x, -100.0, 100.0) * IMP_FIXED));
			atomicAdd(absorb_buckets[h].sum_vz_fp, int(clamp(vel.z, -100.0, 100.0) * IMP_FIXED));
			atomicAdd(absorb_buckets[h].sum_y_fp, int(clamp(absorbY, -4000.0, 4000.0) * ABSORB_Y_FIXED));
			atomicOr(absorb_buckets[h].flags, hitFlag);
			return;
		}
		h = (h + 1u) & (ABSORB_SLOTS - 1u);
	}
}

// Register a block, claiming a pool slot on first sight. Idempotent.
void block_touch(ivec3 bc) {
	if (bcounts[0] >= MAXB) {
		return; // pool full -- stop inserting (over-spread degrades locally, not a probe-walk cliff)
	}
	uint key = pack_block(bc);
	uint h = hash_u32(key) & HMASK;
	for (uint t = 0u; t < PROBE_MAX; t++) {
		uint prev = atomicCompSwap(bhash[h], HASH_EMPTY, key);
		if (prev == HASH_EMPTY) {
			uint slot = atomicAdd(bcounts[0], 1u);
			if (slot >= MAXB) {
				slot = MAXB - 1u;
			}
			bkey[slot] = key;
			bhash_val[h] = slot;
			return;
		}
		if (prev == key) {
			return;
		}
		h = (h + 1u) & HMASK;
	}
}

// Look up a block's pool slot, or -1.
int block_lookup(ivec3 bc) {
	uint key = pack_block(bc);
	uint h = hash_u32(key) & HMASK;
	for (uint t = 0u; t < PROBE_MAX; t++) {
		uint k = bhash[h];
		if (k == key) {
			uint v = bhash_val[h];
			for (int g = 0; v == HASH_EMPTY && g < 1024; g++) {
				v = bhash_val[h];
			}
			return int(v);
		}
		if (k == HASH_EMPTY) {
			return -1;
		}
		h = (h + 1u) & HMASK;
	}
	return -1;
}

// Resolve the 8 corner blocks of a particle's stencil (base .. base+2) into pool
// slots. bs[dz*4 + dy*2 + dx]. The stencil crosses a block boundary on an axis
// only when top_bc != base_bc there, so most particles span 1-2 distinct blocks;
// dedup the hash lookups down to that count instead of always probing 8.
void resolve_blocks(ivec3 base_bc, ivec3 top_bc, out int bs[8]) {
	bvec3 split = notEqual(top_bc, base_bc);
	int cache[8];
	bool have[8] = bool[8](false, false, false, false, false, false, false, false);
	for (int dz = 0; dz < 2; dz++) {
		for (int dy = 0; dy < 2; dy++) {
			for (int dx = 0; dx < 2; dx++) {
				int ix = split.x ? dx : 0;
				int iy = split.y ? dy : 0;
				int iz = split.z ? dz : 0;
				int key = iz * 4 + iy * 2 + ix;
				if (!have[key]) {
					cache[key] = block_lookup(base_bc + ivec3(ix, iy, iz));
					have[key] = true;
				}
				bs[dz * 4 + dy * 2 + dx] = cache[key];
			}
		}
	}
}

// Grid buffer index for cell c, given the particle's base block and resolved
// slots. Returns -1 if the owning block is missing.
int cell_slot(ivec3 c, ivec3 base_bc, int bs[8]) {
	ivec3 cbc = c >> 2; // floor(c/4)
	ivec3 d = cbc - base_bc; // 0 or 1 per axis
	int slot = bs[d.z * 4 + d.y * 2 + d.x];
	if (slot < 0) {
		return -1;
	}
	ivec3 lc = c & 3; // c - cbc*4, in [0,3]
	int lin = (lc.z * 4 + lc.y) * 4 + lc.x;
	return slot * BCELLS + lin;
}

// --- baked collider: a field baked by GPUParticlesCollisionSDF3D, in sdf_voxels ---
// Its grid starts with its size (three floats), then x, then y, then z. p is local to
// the collider, with the box the field fills centered on it.

float sdf_voxel(uint first, ivec3 size, ivec3 c) {
	return sdf_voxels[first + uint(c.x + size.x * (c.y + size.y * c.z))];
}

float collider_baked(int i, vec3 p) {
	vec3 half_size = colliders[i].c1.xyz;
	float beyond = length(max(abs(p) - half_size, 0.0));
	if (beyond > DX) {
		return beyond; // too far to touch anything, and no reads
	}
	uint head = uint(colliders[i].c2.w + 0.5);
	ivec3 size = ivec3(sdf_voxels[head], sdf_voxels[head + 1u], sdf_voxels[head + 2u]);
	uint first = head + 3u;
	vec3 g = clamp((p / half_size * 0.5 + 0.5) * vec3(size) - 0.5, vec3(0.0), vec3(size - 1));
	ivec3 a = ivec3(g);
	ivec3 b = min(a + 1, size - 1);
	vec3 f = g - vec3(a);
	float s = mix(
			mix(mix(sdf_voxel(first, size, a), sdf_voxel(first, size, ivec3(b.x, a.y, a.z)), f.x),
					mix(sdf_voxel(first, size, ivec3(a.x, b.y, a.z)), sdf_voxel(first, size, ivec3(b.x, b.y, a.z)), f.x), f.y),
			mix(mix(sdf_voxel(first, size, ivec3(a.x, a.y, b.z)), sdf_voxel(first, size, ivec3(b.x, a.y, b.z)), f.x),
					mix(sdf_voxel(first, size, ivec3(a.x, b.y, b.z)), sdf_voxel(first, size, b), f.x), f.y),
			f.z);
	return s * colliders[i].c1.w + beyond;
}

// --- analytic collider SDF (same as the dense path) ---

vec3 _qrot(vec4 q, vec3 v) {
	return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v);
}

float collider_sdf(int i, vec3 wp) {
	int type = int(colliders[i].c0.w);
	vec3 ctr = colliders[i].c0.xyz;
	if (type == 2) {
		return dot(wp - ctr, normalize(colliders[i].c1.xyz));
	}
	vec4 q = colliders[i].c3;
	vec3 p = _qrot(vec4(-q.xyz, q.w), wp - ctr);
	if (type == 4) {
		return collider_baked(i, p);
	}
	if (type == 5) { // cylinder along local Y
		vec2 d = vec2(length(p.xz) - colliders[i].c1.x, abs(p.y) - colliders[i].c1.y);
		return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0);
	}
	if (type == 1) {
		vec3 d = abs(p) - colliders[i].c1.xyz;
		return length(max(d, 0.0)) + min(max(d.x, max(d.y, d.z)), 0.0);
	}
	if (type == 3) {
		p.y -= clamp(p.y, -colliders[i].c1.y, colliders[i].c1.y);
		return length(p) - colliders[i].c1.x;
	}
	return length(p) - colliders[i].c1.x;
}

vec3 collider_normal(int i, vec3 wp) {
	float e = DX * 0.25;
	vec2 k = vec2(1.0, -1.0);
	vec3 n = k.xyy * collider_sdf(i, wp + k.xyy * e) +
			k.yyx * collider_sdf(i, wp + k.yyx * e) +
			k.yxy * collider_sdf(i, wp + k.yxy * e) +
			k.xxx * collider_sdf(i, wp + k.xxx * e);
	float len = length(n);
	return len > 1e-6 ? n / len : vec3(0.0, 1.0, 0.0);
}
