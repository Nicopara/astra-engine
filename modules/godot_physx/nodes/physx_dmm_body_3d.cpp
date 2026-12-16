/**************************************************************************/
/*  physx_dmm_body_3d.cpp                                                 */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/**************************************************************************/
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

#include "physx_dmm_body_3d.h"

#include "core/math/math_funcs.h"
#include "core/object/class_db.h"
#include "core/string/string_name.h"
#include "core/templates/sort_array.h"

PhysXDmmBody3D::PhysXDmmBody3D() {
	set_particle_count(16384);
	set_mpm_substeps(24);
	set_surface_mesh(false);
	_apply_preset_values(PRESET_RUBBER);
}

void PhysXDmmBody3D::_apply_preset_values(MaterialPreset p_preset) {
	switch (p_preset) {
		case PRESET_RUBBER: {
			material_model = DMM_ELASTIC;
			density = 1100.0f;
			youngs_modulus = 120000.0f;
			poissons_ratio = 0.40f;
			yield_stress = 180000.0f;
			fracture_stress = 200000.0f;
			hardening_modulus = 0.0f;
			damage_rate = 10.0f;
			damage_floor = 0.01f;
			fiber_direction = Vector3(1.0f, 0.0f, 0.0f);
			fiber_stiffness = 0.0f;
			cross_grain_ratio = 0.25f;
			solid_damping = 0.20f;
			toughness_jitter = 0.0f;
		} break;
		case PRESET_DUCTILE_METAL: {
			material_model = DMM_METAL;
			density = 7800.0f;
			youngs_modulus = 2500000.0f;
			poissons_ratio = 0.30f;
			yield_stress = 180000.0f;
			fracture_stress = 500000.0f;
			hardening_modulus = 250000.0f;
			damage_rate = 10.0f;
			damage_floor = 0.01f;
			fiber_direction = Vector3(1.0f, 0.0f, 0.0f);
			fiber_stiffness = 0.0f;
			cross_grain_ratio = 0.25f;
			solid_damping = 0.30f;
			toughness_jitter = 0.05f;
		} break;
		case PRESET_BRITTLE_GLASS: {
			material_model = DMM_BRITTLE;
			density = 2500.0f;
			youngs_modulus = 1000000.0f;
			poissons_ratio = 0.22f;
			yield_stress = 180000.0f;
			fracture_stress = 55000.0f;
			hardening_modulus = 0.0f;
			damage_rate = 14.0f;
			damage_floor = 0.005f;
			fiber_direction = Vector3(1.0f, 0.0f, 0.0f);
			fiber_stiffness = 0.0f;
			cross_grain_ratio = 0.25f;
			solid_damping = 0.20f;
			toughness_jitter = 0.15f;
		} break;
		case PRESET_CONCRETE: {
			material_model = DMM_BRITTLE;
			density = 2400.0f;
			youngs_modulus = 1100000.0f;
			poissons_ratio = 0.20f;
			yield_stress = 180000.0f;
			fracture_stress = 42000.0f;
			hardening_modulus = 0.0f;
			damage_rate = 6.0f;
			damage_floor = 0.01f;
			fiber_direction = Vector3(1.0f, 0.0f, 0.0f);
			fiber_stiffness = 0.0f;
			cross_grain_ratio = 0.25f;
			solid_damping = 0.35f;
			toughness_jitter = 0.20f;
		} break;
		case PRESET_ANISOTROPIC_WOOD: {
			material_model = DMM_WOOD;
			density = 650.0f;
			youngs_modulus = 70000.0f;
			poissons_ratio = 0.30f;
			yield_stress = 180000.0f;
			fracture_stress = 50000.0f;
			hardening_modulus = 0.0f;
			damage_rate = 10.0f;
			damage_floor = 0.01f;
			fiber_direction = Vector3(1.0f, 0.0f, 0.0f);
			fiber_stiffness = 210000.0f;
			cross_grain_ratio = 0.25f;
			solid_damping = 0.25f;
			toughness_jitter = 0.15f;
		} break;
		case PRESET_CUSTOM:
			break;
	}
}

void PhysXDmmBody3D::_voxelize_seed_mesh(float p_dx, LocalVector<Vector3> &r_positions) const {
	r_positions.clear();
	if (seed_mesh.is_null() || p_dx <= 1e-5f) {
		return;
	}

	const Vector<Face3> faces = seed_mesh->get_faces();
	const int tri_count = faces.size();
	if (tri_count <= 0) {
		return;
	}

	Transform3D xf = get_global_transform();
	xf.basis = xf.basis * Basis::from_scale(seed_mesh_scale);

	struct Tri {
		Vector3 a, b, c;
		float min_y, max_y;
		float min_z, max_z;
	};
	LocalVector<Tri> tris;
	tris.resize(tri_count);

	AABB mesh_aabb;
	for (int i = 0; i < tri_count; i++) {
		const Face3 &f = faces[i];
		Tri &t = tris[i];
		t.a = xf.xform(f.vertex[0]);
		t.b = xf.xform(f.vertex[1]);
		t.c = xf.xform(f.vertex[2]);
		t.min_y = MIN(t.a.y, MIN(t.b.y, t.c.y));
		t.max_y = MAX(t.a.y, MAX(t.b.y, t.c.y));
		t.min_z = MIN(t.a.z, MIN(t.b.z, t.c.z));
		t.max_z = MAX(t.a.z, MAX(t.b.z, t.c.z));
		if (i == 0) {
			mesh_aabb = AABB(t.a, Vector3());
		} else {
			mesh_aabb.expand_to(t.a);
		}
		mesh_aabb.expand_to(t.b);
		mesh_aabb.expand_to(t.c);
	}

	const Vector3 center = get_global_transform().origin;
	const Vector3 domain = get_mpm_domain_size();
	const Vector3 margin(p_dx * 2.0f, p_dx * 2.0f, p_dx * 2.0f);
	const Vector3 dmin = center - domain * 0.5f + margin;
	const Vector3 dmax = center + domain * 0.5f - margin;

	const Vector3 vmin = mesh_aabb.position.max(dmin);
	const Vector3 vmax = (mesh_aabb.position + mesh_aabb.size).min(dmax);
	if (vmin.x >= vmax.x || vmin.y >= vmax.y || vmin.z >= vmax.z) {
		WARN_PRINT_ONCE("PhysXDmmBody3D: seed_mesh lies outside mpm_domain_size; falling back to spawn_region_size.");
		return;
	}

	const float spacing = p_dx * 0.5f;
	const int ny = CLAMP((int)Math::ceil((vmax.y - vmin.y) / spacing), 1, 256);
	const int nz = CLAMP((int)Math::ceil((vmax.z - vmin.z) / spacing), 1, 256);
	const int nx = CLAMP((int)Math::ceil((vmax.x - vmin.x) / spacing), 1, 256);

	// Bucket triangles by Y scanline so even dense proxy meshes voxelize quickly.
	LocalVector<LocalVector<int>> y_buckets;
	y_buckets.resize(ny);
	for (int i = 0; i < tri_count; i++) {
		int y0 = CLAMP((int)Math::floor((tris[i].min_y - vmin.y) / spacing) - 1, 0, ny - 1);
		int y1 = CLAMP((int)Math::ceil((tris[i].max_y - vmin.y) / spacing) + 1, 0, ny - 1);
		for (int yi = y0; yi <= y1; yi++) {
			y_buckets[yi].push_back(i);
		}
	}

	LocalVector<Vector3> candidates;
	LocalVector<float> hits;
	for (int yi = 0; yi < ny; yi++) {
		const LocalVector<int> &bucket = y_buckets[yi];
		if (bucket.is_empty()) {
			continue;
		}
		const float yp = vmin.y + ((float)yi + 0.5f) * spacing + 1.37e-5f;
		for (int zi = 0; zi < nz; zi++) {
			const float zp = vmin.z + ((float)zi + 0.5f) * spacing + 2.71e-5f;
			hits.clear();
			for (uint32_t bi = 0; bi < bucket.size(); bi++) {
				const Tri &t = tris[bucket[bi]];
				if (yp < t.min_y || yp > t.max_y || zp < t.min_z || zp > t.max_z) {
					continue;
				}
				const float y0 = t.a.y - yp;
				const float z0 = t.a.z - zp;
				const float y1 = t.b.y - yp;
				const float z1 = t.b.z - zp;
				const float y2 = t.c.y - yp;
				const float z2 = t.c.z - zp;
				const float e0 = y1 * z2 - z1 * y2;
				const float e1 = y2 * z0 - z2 * y0;
				const float e2 = y0 * z1 - z0 * y1;
				const float det = e0 + e1 + e2;
				if (Math::abs(det) <= 1e-12f) {
					continue;
				}
				if ((e0 >= 0.0f && e1 >= 0.0f && e2 >= 0.0f) || (e0 <= 0.0f && e1 <= 0.0f && e2 <= 0.0f)) {
					const float inv_det = 1.0f / det;
					const float x_hit = (e0 * t.a.x + e1 * t.b.x + e2 * t.c.x) * inv_det;
					hits.push_back(x_hit);
				}
			}
			if (hits.size() < 2) {
				continue;
			}
			SortArray<float> sorter;
			sorter.sort(hits.ptr(), hits.size());
			if ((hits.size() & 1) != 0) {
				LocalVector<float> dedup;
				dedup.reserve(hits.size());
				for (uint32_t k = 0; k < hits.size(); k++) {
					if (k + 1 < hits.size() && Math::abs(hits[k + 1] - hits[k]) < 1e-4f) {
						dedup.push_back(0.5f * (hits[k] + hits[k + 1]));
						k++;
					} else {
						dedup.push_back(hits[k]);
					}
				}
				hits = dedup;
			}
			for (uint32_t k = 0; k + 1 < hits.size(); k += 2) {
				const float xa = hits[k];
				const float xb = hits[k + 1];
				const int x0 = MAX(0, (int)Math::ceil((xa - (vmin.x + 0.5f * spacing)) / spacing));
				const int x1 = MIN(nx - 1, (int)Math::floor((xb - (vmin.x + 0.5f * spacing)) / spacing));
				for (int xi = x0; xi <= x1; xi++) {
					const float xp = vmin.x + ((float)xi + 0.5f) * spacing;
					candidates.push_back(Vector3(xp, yp - 1.37e-5f, zp - 2.71e-5f));
				}
			}
		}
	}

	if (candidates.is_empty()) {
		WARN_PRINT_ONCE("PhysXDmmBody3D: seed_mesh produced 0 interior voxels (must be a closed watertight volume); falling back to spawn_region_size.");
		return;
	}

	const int cap = MAX(get_particle_count(), 1);
	if ((int)candidates.size() <= cap) {
		r_positions = candidates;
		return;
	}

	// Uniformly thin across the full volume so large meshes stay balanced.
	r_positions.resize(cap);
	const int64_t total = (int64_t)candidates.size();
	for (int i = 0; i < cap; i++) {
		r_positions[i] = candidates[(int)(((int64_t)i * total) / cap)];
	}
}

void PhysXDmmBody3D::_populate_dmm_settings(MPMFluidSolver::Settings &r_s) const {
	r_s.material_model = static_cast<MPMFluidSolver::MaterialModel>((int)material_model);
	r_s.rest_density = density;
	r_s.youngs_modulus = youngs_modulus;
	r_s.poissons_ratio = poissons_ratio;
	r_s.yield_stress = yield_stress;
	r_s.fracture_stress = fracture_stress;
	r_s.hardening_modulus = hardening_modulus;
	r_s.damage_rate = damage_rate;
	r_s.damage_floor = damage_floor;
	const Basis rot = get_global_transform().basis.orthonormalized();
	const Vector3 world_fiber = rot.xform(fiber_direction);
	r_s.fiber_direction = (world_fiber.length_squared() > 1e-6f) ? world_fiber.normalized() : Vector3(1.0f, 0.0f, 0.0f);
	r_s.fiber_stiffness = fiber_stiffness;
	r_s.cross_grain_ratio = cross_grain_ratio;
	r_s.solid_damping = solid_damping;
	r_s.toughness_jitter = toughness_jitter;
	r_s.orient_particles = orient_particles;
	r_s.pack_custom_data = pack_custom_data;

	fractured_seen.clear();
	fractured_count = 0;
	average_damage = 0.0f;
	max_plastic_strain = 0.0f;

	if (seed_mesh.is_valid()) {
		const int gres = CLAMP(_mpm_resolved_grid_res(), 8, 128);
		const float dx_est = get_mpm_domain_size().x / (float)gres;
		_voxelize_seed_mesh(dx_est, r_s.custom_seed_positions);
	}
}

void PhysXDmmBody3D::_on_mpm_buffer_updated(const PackedFloat32Array &p_buffer, int p_count, int p_stride) {
	if (p_count <= 0 || p_stride < 16 || p_buffer.size() < p_count * p_stride) {
		return;
	}
	if ((int)fractured_seen.size() != p_count) {
		fractured_seen.resize(p_count);
		memset(fractured_seen.ptr(), 0, fractured_seen.size());
		fractured_count = 0;
	}

	const float *buf = p_buffer.ptr();
	double sum_dmg = 0.0;
	float max_aux = 0.0f;
	int new_fractured = 0;
	Vector3 burst_pos;

	for (int i = 0; i < p_count; i++) {
		const float *o = buf + i * p_stride;
		const float dmg = o[12];
		const float aux = o[13];
		const float tag = o[15];
		sum_dmg += dmg;
		if (aux > max_aux) {
			max_aux = aux;
		}
		if (tag > 0.5f && fractured_seen[i] == 0) {
			fractured_seen[i] = 1;
			burst_pos += Vector3(o[3], o[7], o[11]);
			new_fractured++;
		}
	}

	average_damage = (float)(sum_dmg / (double)p_count);
	max_plastic_strain = max_aux;

	if (new_fractured > 0) {
		fractured_count += new_fractured;
		emit_signal(SNAME("fracture_burst"), burst_pos / (float)new_fractured, new_fractured);
	}
}

void PhysXDmmBody3D::_reconfigure_if_live() {
	if (spawned && _mpm_path()) {
		_mpm_configure(!_mpm_emit_mode);
	}
}

void PhysXDmmBody3D::set_preset(MaterialPreset p_preset) {
	preset = p_preset;
	_apply_preset_values(preset);
	notify_property_list_changed();
	_reconfigure_if_live();
}

void PhysXDmmBody3D::set_material_model(DmmModel p_model) {
	material_model = p_model;
	preset = PRESET_CUSTOM;
	notify_property_list_changed();
	_reconfigure_if_live();
}

void PhysXDmmBody3D::set_density(float p_v) {
	density = CLAMP(p_v, 50.0f, 20000.0f);
	_reconfigure_if_live();
}

void PhysXDmmBody3D::set_youngs_modulus(float p_v) {
	youngs_modulus = MAX(p_v, 100.0f);
	_reconfigure_if_live();
}

void PhysXDmmBody3D::set_poissons_ratio(float p_v) {
	poissons_ratio = CLAMP(p_v, 0.05f, 0.46f);
	_reconfigure_if_live();
}

void PhysXDmmBody3D::set_yield_stress(float p_v) {
	yield_stress = MAX(p_v, 100.0f);
	_reconfigure_if_live();
}

void PhysXDmmBody3D::set_fracture_stress(float p_v) {
	fracture_stress = MAX(p_v, 100.0f);
	_reconfigure_if_live();
}

void PhysXDmmBody3D::set_hardening_modulus(float p_v) {
	hardening_modulus = MAX(p_v, 0.0f);
	_reconfigure_if_live();
}

void PhysXDmmBody3D::set_damage_rate(float p_v) {
	damage_rate = MAX(p_v, 0.1f);
	_reconfigure_if_live();
}

void PhysXDmmBody3D::set_damage_floor(float p_v) {
	damage_floor = CLAMP(p_v, 0.0001f, 0.25f);
	_reconfigure_if_live();
}

void PhysXDmmBody3D::set_fiber_direction(const Vector3 &p_dir) {
	fiber_direction = (p_dir.length_squared() > 1e-6f) ? p_dir.normalized() : Vector3(1.0f, 0.0f, 0.0f);
	_reconfigure_if_live();
}

void PhysXDmmBody3D::set_fiber_stiffness(float p_v) {
	fiber_stiffness = MAX(p_v, 0.0f);
	_reconfigure_if_live();
}

void PhysXDmmBody3D::set_cross_grain_ratio(float p_v) {
	cross_grain_ratio = CLAMP(p_v, 0.05f, 1.0f);
	_reconfigure_if_live();
}

void PhysXDmmBody3D::set_solid_damping(float p_v) {
	solid_damping = MAX(p_v, 0.0f);
	_reconfigure_if_live();
}

void PhysXDmmBody3D::set_toughness_jitter(float p_v) {
	toughness_jitter = CLAMP(p_v, 0.0f, 0.45f);
	_reconfigure_if_live();
}

void PhysXDmmBody3D::set_orient_particles(bool p_enable) {
	orient_particles = p_enable;
	_reconfigure_if_live();
}

void PhysXDmmBody3D::set_pack_custom_data(bool p_enable) {
	pack_custom_data = p_enable;
	_reconfigure_if_live();
}

void PhysXDmmBody3D::set_seed_mesh(const Ref<Mesh> &p_mesh) {
	seed_mesh = p_mesh;
	_reconfigure_if_live();
}

void PhysXDmmBody3D::set_seed_mesh_scale(const Vector3 &p_scale) {
	seed_mesh_scale = Vector3(MAX(Math::abs(p_scale.x), 0.01f), MAX(Math::abs(p_scale.y), 0.01f), MAX(Math::abs(p_scale.z), 0.01f));
	_reconfigure_if_live();
}

String PhysXDmmBody3D::get_material_model_name() const {
	switch (material_model) {
		case DMM_ELASTIC:
			return "Elastic Rubber";
		case DMM_METAL:
			return "Ductile Metal";
		case DMM_BRITTLE:
			return "Brittle Fracture";
		case DMM_WOOD:
			return "Anisotropic Wood";
	}
	return "Unknown";
}

// Hide liquid/screen-space properties unrelated to DMM solids, while keeping
// surface_mesh available so deformable rubber/metal can optionally use Marching Cubes.
void PhysXDmmBody3D::_validate_property(PropertyInfo &p_property) const {
	const StringName &n = p_property.name;
	if (n == SNAME("viscosity") || n == SNAME("surface_tension") || n == SNAME("cohesion") ||
			n == SNAME("vorticity") || n == SNAME("surface_anisotropy") || n == SNAME("screen_space") ||
			n == SNAME("screen_space_resolution") || n == SNAME("screen_space_radius") ||
			n == SNAME("screen_space_smoothing") || n == SNAME("screen_space_refraction") ||
			n == SNAME("screen_space_tint") || n == SNAME("foam_enabled") ||
			n == SNAME("foam_particle_count") || n == SNAME("foam_lifetime") ||
			n == SNAME("foam_threshold") || n == SNAME("foam_buoyancy") || n == SNAME("foam_size") ||
			n == SNAME("adhesion") || n == SNAME("surface_friction") || n == SNAME("mpm_stiffness") ||
			n == SNAME("render_mode")) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		return;
	}
	if ((n == SNAME("yield_stress") || n == SNAME("hardening_modulus")) && material_model != DMM_METAL) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		return;
	}
	if ((n == SNAME("fracture_stress") || n == SNAME("damage_rate") || n == SNAME("damage_floor")) &&
			material_model != DMM_BRITTLE && material_model != DMM_WOOD) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		return;
	}
	if ((n == SNAME("fiber_direction") || n == SNAME("fiber_stiffness") || n == SNAME("cross_grain_ratio")) &&
			material_model != DMM_WOOD) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		return;
	}
}

void PhysXDmmBody3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_preset", "preset"), &PhysXDmmBody3D::set_preset);
	ClassDB::bind_method(D_METHOD("get_preset"), &PhysXDmmBody3D::get_preset);
	ClassDB::bind_method(D_METHOD("set_material_model", "model"), &PhysXDmmBody3D::set_material_model);
	ClassDB::bind_method(D_METHOD("get_material_model"), &PhysXDmmBody3D::get_material_model);
	ClassDB::bind_method(D_METHOD("set_density", "density"), &PhysXDmmBody3D::set_density);
	ClassDB::bind_method(D_METHOD("get_density"), &PhysXDmmBody3D::get_density);
	ClassDB::bind_method(D_METHOD("set_youngs_modulus", "modulus"), &PhysXDmmBody3D::set_youngs_modulus);
	ClassDB::bind_method(D_METHOD("get_youngs_modulus"), &PhysXDmmBody3D::get_youngs_modulus);
	ClassDB::bind_method(D_METHOD("set_poissons_ratio", "ratio"), &PhysXDmmBody3D::set_poissons_ratio);
	ClassDB::bind_method(D_METHOD("get_poissons_ratio"), &PhysXDmmBody3D::get_poissons_ratio);
	ClassDB::bind_method(D_METHOD("set_yield_stress", "stress"), &PhysXDmmBody3D::set_yield_stress);
	ClassDB::bind_method(D_METHOD("get_yield_stress"), &PhysXDmmBody3D::get_yield_stress);
	ClassDB::bind_method(D_METHOD("set_fracture_stress", "stress"), &PhysXDmmBody3D::set_fracture_stress);
	ClassDB::bind_method(D_METHOD("get_fracture_stress"), &PhysXDmmBody3D::get_fracture_stress);
	ClassDB::bind_method(D_METHOD("set_hardening_modulus", "modulus"), &PhysXDmmBody3D::set_hardening_modulus);
	ClassDB::bind_method(D_METHOD("get_hardening_modulus"), &PhysXDmmBody3D::get_hardening_modulus);
	ClassDB::bind_method(D_METHOD("set_damage_rate", "rate"), &PhysXDmmBody3D::set_damage_rate);
	ClassDB::bind_method(D_METHOD("get_damage_rate"), &PhysXDmmBody3D::get_damage_rate);
	ClassDB::bind_method(D_METHOD("set_damage_floor", "floor"), &PhysXDmmBody3D::set_damage_floor);
	ClassDB::bind_method(D_METHOD("get_damage_floor"), &PhysXDmmBody3D::get_damage_floor);
	ClassDB::bind_method(D_METHOD("set_fiber_direction", "direction"), &PhysXDmmBody3D::set_fiber_direction);
	ClassDB::bind_method(D_METHOD("get_fiber_direction"), &PhysXDmmBody3D::get_fiber_direction);
	ClassDB::bind_method(D_METHOD("set_fiber_stiffness", "stiffness"), &PhysXDmmBody3D::set_fiber_stiffness);
	ClassDB::bind_method(D_METHOD("get_fiber_stiffness"), &PhysXDmmBody3D::get_fiber_stiffness);
	ClassDB::bind_method(D_METHOD("set_cross_grain_ratio", "ratio"), &PhysXDmmBody3D::set_cross_grain_ratio);
	ClassDB::bind_method(D_METHOD("get_cross_grain_ratio"), &PhysXDmmBody3D::get_cross_grain_ratio);
	ClassDB::bind_method(D_METHOD("set_solid_damping", "damping"), &PhysXDmmBody3D::set_solid_damping);
	ClassDB::bind_method(D_METHOD("get_solid_damping"), &PhysXDmmBody3D::get_solid_damping);
	ClassDB::bind_method(D_METHOD("set_toughness_jitter", "jitter"), &PhysXDmmBody3D::set_toughness_jitter);
	ClassDB::bind_method(D_METHOD("get_toughness_jitter"), &PhysXDmmBody3D::get_toughness_jitter);
	ClassDB::bind_method(D_METHOD("set_orient_particles", "enable"), &PhysXDmmBody3D::set_orient_particles);
	ClassDB::bind_method(D_METHOD("is_orient_particles"), &PhysXDmmBody3D::is_orient_particles);
	ClassDB::bind_method(D_METHOD("set_pack_custom_data", "enable"), &PhysXDmmBody3D::set_pack_custom_data);
	ClassDB::bind_method(D_METHOD("is_pack_custom_data"), &PhysXDmmBody3D::is_pack_custom_data);
	ClassDB::bind_method(D_METHOD("set_seed_mesh", "mesh"), &PhysXDmmBody3D::set_seed_mesh);
	ClassDB::bind_method(D_METHOD("get_seed_mesh"), &PhysXDmmBody3D::get_seed_mesh);
	ClassDB::bind_method(D_METHOD("set_seed_mesh_scale", "scale"), &PhysXDmmBody3D::set_seed_mesh_scale);
	ClassDB::bind_method(D_METHOD("get_seed_mesh_scale"), &PhysXDmmBody3D::get_seed_mesh_scale);

	ClassDB::bind_method(D_METHOD("get_fractured_particle_count"), &PhysXDmmBody3D::get_fractured_particle_count);
	ClassDB::bind_method(D_METHOD("get_average_damage"), &PhysXDmmBody3D::get_average_damage);
	ClassDB::bind_method(D_METHOD("get_max_plastic_strain"), &PhysXDmmBody3D::get_max_plastic_strain);
	ClassDB::bind_method(D_METHOD("get_material_model_name"), &PhysXDmmBody3D::get_material_model_name);

	ADD_GROUP("DMM Material", "");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "preset", PROPERTY_HINT_ENUM, "Rubber,Ductile Metal,Brittle Glass,Concrete,Anisotropic Wood,Custom"), "set_preset", "get_preset");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "material_model", PROPERTY_HINT_ENUM, "Elastic Rubber:2,Ductile Metal:3,Brittle Fracture:4,Anisotropic Wood:5"), "set_material_model", "get_material_model");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "density", PROPERTY_HINT_RANGE, "50,20000,10,suffix:kg/m³"), "set_density", "get_density");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "youngs_modulus", PROPERTY_HINT_RANGE, "100,10000000,100,or_greater,suffix:Pa"), "set_youngs_modulus", "get_youngs_modulus");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "poissons_ratio", PROPERTY_HINT_RANGE, "0.05,0.46,0.01"), "set_poissons_ratio", "get_poissons_ratio");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "solid_damping", PROPERTY_HINT_RANGE, "0,10,0.05,or_greater"), "set_solid_damping", "get_solid_damping");

	ADD_GROUP("DMM Plasticity & Fracture", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "yield_stress", PROPERTY_HINT_RANGE, "100,5000000,100,or_greater,suffix:Pa"), "set_yield_stress", "get_yield_stress");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "hardening_modulus", PROPERTY_HINT_RANGE, "0,5000000,100,or_greater,suffix:Pa"), "set_hardening_modulus", "get_hardening_modulus");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fracture_stress", PROPERTY_HINT_RANGE, "100,5000000,100,or_greater,suffix:Pa"), "set_fracture_stress", "get_fracture_stress");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "damage_rate", PROPERTY_HINT_RANGE, "0.1,50,0.1,or_greater"), "set_damage_rate", "get_damage_rate");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "damage_floor", PROPERTY_HINT_RANGE, "0.0001,0.25,0.001"), "set_damage_floor", "get_damage_floor");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "toughness_jitter", PROPERTY_HINT_RANGE, "0,0.45,0.01"), "set_toughness_jitter", "get_toughness_jitter");

	ADD_GROUP("DMM Wood Anisotropy", "");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "fiber_direction"), "set_fiber_direction", "get_fiber_direction");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fiber_stiffness", PROPERTY_HINT_RANGE, "0,10000000,100,or_greater,suffix:Pa"), "set_fiber_stiffness", "get_fiber_stiffness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cross_grain_ratio", PROPERTY_HINT_RANGE, "0.05,1.0,0.01"), "set_cross_grain_ratio", "get_cross_grain_ratio");

	ADD_GROUP("DMM Rendering & Seeding", "");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "orient_particles"), "set_orient_particles", "is_orient_particles");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "pack_custom_data"), "set_pack_custom_data", "is_pack_custom_data");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "seed_mesh", PROPERTY_HINT_RESOURCE_TYPE, "Mesh"), "set_seed_mesh", "get_seed_mesh");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "seed_mesh_scale"), "set_seed_mesh_scale", "get_seed_mesh_scale");

	ADD_SIGNAL(MethodInfo("fracture_burst", PropertyInfo(Variant::VECTOR3, "position"), PropertyInfo(Variant::INT, "fractured_count")));

	BIND_ENUM_CONSTANT(PRESET_RUBBER);
	BIND_ENUM_CONSTANT(PRESET_DUCTILE_METAL);
	BIND_ENUM_CONSTANT(PRESET_BRITTLE_GLASS);
	BIND_ENUM_CONSTANT(PRESET_CONCRETE);
	BIND_ENUM_CONSTANT(PRESET_ANISOTROPIC_WOOD);
	BIND_ENUM_CONSTANT(PRESET_CUSTOM);

	BIND_ENUM_CONSTANT(DMM_ELASTIC);
	BIND_ENUM_CONSTANT(DMM_METAL);
	BIND_ENUM_CONSTANT(DMM_BRITTLE);
	BIND_ENUM_CONSTANT(DMM_WOOD);
}
