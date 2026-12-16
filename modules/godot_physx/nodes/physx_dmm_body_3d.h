/**************************************************************************/
/*  physx_dmm_body_3d.h                                                   */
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

#pragma once

#include "physx_particle_fluid_3d.h"

// Digital Molecular Matter (DMM) deformable and fracturing solid built on the
// dense Vulkan MLS-MPM solver. Shares PhysXParticleFluid3D's lifecycle,
// colliders, two-way RigidBody3D impulses, and optional Marching Cubes
// isosurface, while replacing fluids with four solid continuum models:
//   * Elastic Rubber     -- Fixed Corotated hyperelasticity
//   * Ductile Metal      -- Hencky + von Mises J2 plasticity with hardening
//   * Brittle Fracture   -- Rankine tensile damage + rubble compression
//   * Anisotropic Wood   -- Fiber-reinforced + dual cross/along-grain breaks
class PhysXDmmBody3D : public PhysXParticleFluid3D {
	GDCLASS(PhysXDmmBody3D, PhysXParticleFluid3D);

public:
	enum MaterialPreset {
		PRESET_RUBBER,
		PRESET_DUCTILE_METAL,
		PRESET_BRITTLE_GLASS,
		PRESET_CONCRETE,
		PRESET_ANISOTROPIC_WOOD,
		PRESET_CUSTOM,
	};

	enum DmmModel {
		DMM_ELASTIC = MPMFluidSolver::MATERIAL_ELASTIC,
		DMM_METAL = MPMFluidSolver::MATERIAL_METAL,
		DMM_BRITTLE = MPMFluidSolver::MATERIAL_BRITTLE,
		DMM_WOOD = MPMFluidSolver::MATERIAL_WOOD,
	};

private:
	MaterialPreset preset = PRESET_RUBBER;
	DmmModel material_model = DMM_ELASTIC;

	float density = 1100.0f;
	float youngs_modulus = 120000.0f;
	float poissons_ratio = 0.40f;
	float yield_stress = 180000.0f;
	float fracture_stress = 55000.0f;
	float hardening_modulus = 250000.0f;
	float damage_rate = 12.0f;
	float damage_floor = 0.01f;
	Vector3 fiber_direction = Vector3(1.0f, 0.0f, 0.0f);
	float fiber_stiffness = 210000.0f;
	float cross_grain_ratio = 0.25f;
	float solid_damping = 0.20f;
	float toughness_jitter = 0.15f;
	bool orient_particles = true;
	bool pack_custom_data = true;

	Ref<Mesh> seed_mesh;
	Vector3 seed_mesh_scale = Vector3(1.0f, 1.0f, 1.0f);

	mutable LocalVector<uint8_t> fractured_seen;
	mutable int fractured_count = 0;
	mutable float average_damage = 0.0f;
	mutable float max_plastic_strain = 0.0f;

	void _apply_preset_values(MaterialPreset p_preset);
	void _voxelize_seed_mesh(float p_dx, LocalVector<Vector3> &r_positions) const;

protected:
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

	bool _is_dmm_solid() const override { return true; }
	bool _dmm_pack_custom_data() const override { return pack_custom_data; }
	void _populate_dmm_settings(MPMFluidSolver::Settings &r_s) const override;
	void _on_mpm_buffer_updated(const PackedFloat32Array &p_buffer, int p_count, int p_stride) override;

	void _reconfigure_if_live();

public:
	PhysXDmmBody3D();

	void set_preset(MaterialPreset p_preset);
	MaterialPreset get_preset() const { return preset; }

	void set_material_model(DmmModel p_model);
	DmmModel get_material_model() const { return material_model; }

	void set_density(float p_v);
	float get_density() const { return density; }

	void set_youngs_modulus(float p_v);
	float get_youngs_modulus() const { return youngs_modulus; }

	void set_poissons_ratio(float p_v);
	float get_poissons_ratio() const { return poissons_ratio; }

	void set_yield_stress(float p_v);
	float get_yield_stress() const { return yield_stress; }

	void set_fracture_stress(float p_v);
	float get_fracture_stress() const { return fracture_stress; }

	void set_hardening_modulus(float p_v);
	float get_hardening_modulus() const { return hardening_modulus; }

	void set_damage_rate(float p_v);
	float get_damage_rate() const { return damage_rate; }

	void set_damage_floor(float p_v);
	float get_damage_floor() const { return damage_floor; }

	void set_fiber_direction(const Vector3 &p_dir);
	Vector3 get_fiber_direction() const { return fiber_direction; }

	void set_fiber_stiffness(float p_v);
	float get_fiber_stiffness() const { return fiber_stiffness; }

	void set_cross_grain_ratio(float p_v);
	float get_cross_grain_ratio() const { return cross_grain_ratio; }

	void set_solid_damping(float p_v);
	float get_solid_damping() const { return solid_damping; }

	void set_toughness_jitter(float p_v);
	float get_toughness_jitter() const { return toughness_jitter; }

	void set_orient_particles(bool p_enable);
	bool is_orient_particles() const { return orient_particles; }

	void set_pack_custom_data(bool p_enable);
	bool is_pack_custom_data() const { return pack_custom_data; }

	void set_seed_mesh(const Ref<Mesh> &p_mesh);
	Ref<Mesh> get_seed_mesh() const { return seed_mesh; }

	void set_seed_mesh_scale(const Vector3 &p_scale);
	Vector3 get_seed_mesh_scale() const { return seed_mesh_scale; }

	int get_fractured_particle_count() const { return fractured_count; }
	float get_average_damage() const { return average_damage; }
	float get_max_plastic_strain() const { return max_plastic_strain; }
	String get_material_model_name() const;
};

VARIANT_ENUM_CAST(PhysXDmmBody3D::MaterialPreset);
VARIANT_ENUM_CAST(PhysXDmmBody3D::DmmModel);
