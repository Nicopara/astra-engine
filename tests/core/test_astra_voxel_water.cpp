/**************************************************************************/
/*  test_astra_voxel_water.cpp                                            */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_astra_voxel_water)

#include "core/io/dir_access.h"
#include "core/os/os.h"
#include "modules/astra_voxel/astra_voxel_abi.h"
#include "modules/godot_physx/nodes/physx_particle_fluid_3d.h"
#include "modules/godot_physx/water/physx_water_surface_3d.h"

#include <vector>

namespace TestAstraVoxelWater {

TEST_CASE("[Astra.VoxelWater] Water chunk storage, meshing, region persistence, and PhysX water APIs") {
	astra_voxel_clear_planets();

	AstraVoxelPlanetDesc desc{};
	desc.center_x = 0.0;
	desc.center_y = -6371000.0;
	desc.center_z = 0.0;
	desc.radius_m = 6371000.0;
	desc.terrain_amplitude_m = 0.0f;
	desc.macro_frequency = 0.001f;
	desc.cave_strength = 0.0f;
	desc.base_voxel_size_m = 1.0f;
	desc.chunk_span = 16;
	desc.seed = 9942U;

	int64_t pid = astra_voxel_create_planet(&desc);
	REQUIRE(pid > 0);

	// Carve a 6m crater centered inside chunk (0, 0, 0) at (8, 0, 8).
	AstraVoxelEditOp carve{};
	carve.center_x = 8.0;
	carve.center_y = 0.0;
	carve.center_z = 8.0;
	carve.radius_m = 6.0f;
	carve.smoothness_m = 0.5f;
	carve.kind = ASTRA_VOXEL_CARVE_SPHERE;
	carve.brush_profile = ASTRA_VOXEL_BRUSH_SMOOTH;
	carve.material_id = 3;
	carve.seed = 11U;
	CHECK(astra_voxel_apply_edit(pid, &carve, nullptr, 0) > 0);

	// Populate a calm water pool sitting at surface_offset_m = -0.5m inside the crater.
	std::vector<AstraVoxelWaterCell> cells(16 * 16);
	for (int z = 0; z < 16; ++z) {
		for (int x = 0; x < 16; ++x) {
			float dx = (float)(x - 8);
			float dz = (float)(z - 8);
			float dist = Math::sqrt(dx * dx + dz * dz);
			AstraVoxelWaterCell &c = cells[(size_t)(z * 16 + x)];
			if (dist <= 4.5f) {
				c.surface_offset_m = -0.5f;
				c.depth_m = 4.5f - dist * 0.5f;
				c.flow_speed = 0.25f;
				c.flags = 2U;
			}
		}
	}

	CHECK(astra_voxel_set_water_chunk(pid, 0, -1, 0, cells.data(), (int32_t)cells.size()) == 256);
	CHECK(astra_voxel_get_water_chunk_count(pid) == 1);

	std::vector<AstraVoxelVertex> verts(512);
	std::vector<int32_t> indices(2048);
	int32_t v_count = 0;
	int32_t i_count = 0;
	CHECK(astra_voxel_mesh_water_chunk(pid, 0, 0, -1, 0, verts.data(), (int32_t)verts.size(), indices.data(), (int32_t)indices.size(), &v_count, &i_count) == 1);
	CHECK(v_count > 0);
	CHECK(i_count > 0);
	CHECK((i_count % 3) == 0);
	CHECK(verts[0].ny > 0.9f);

	String tmp_dir = OS::get_singleton()->get_cache_path().path_join("astra_voxel_water_test");
	CharString utf8 = tmp_dir.utf8();
	CHECK(astra_voxel_save_region(pid, utf8.get_data()) >= 2); // 1 edit + 1 water chunk

	astra_voxel_destroy_planet(pid);
	int64_t pid2 = astra_voxel_create_planet(&desc);
	REQUIRE(pid2 > 0);
	CHECK(astra_voxel_load_region(pid2, utf8.get_data()) >= 2);
	CHECK(astra_voxel_get_water_chunk_count(pid2) == 1);

	std::vector<AstraVoxelWaterCell> loaded_cells(256);
	CHECK(astra_voxel_get_water_chunk(pid2, 0, -1, 0, loaded_cells.data(), (int32_t)loaded_cells.size()) == 256);
	CHECK(loaded_cells[8 * 16 + 8].depth_m == doctest::Approx(4.5f));

	// Verify PhysXWaterSurface3D depth grid binding + toroidal shift window API cleanly in headless mode.
	PhysXWaterSurface3D *surf = memnew(PhysXWaterSurface3D);
	surf->set_grid_resolution(8);
	PackedFloat32Array depth_grid;
	depth_grid.resize(64);
	depth_grid.fill(2.5f);
	surf->set_cell_depth_grid(depth_grid);
	CHECK(surf->get_cell_depth_grid().size() == 64);
	CHECK(surf->get_cell_depth_grid()[0] == doctest::Approx(2.5f));
	memdelete(surf);

	// Verify PhysXParticleFluid3D voxel SDF setter & particle volume API.
	PhysXParticleFluid3D *fluid = memnew(PhysXParticleFluid3D);
	PackedFloat32Array sdf_vals;
	sdf_vals.resize(8); // 2x2x2
	sdf_vals.fill(-1.0f);
	fluid->set_voxel_sdf_collider(Transform3D(), Vector3(2, 2, 2), Vector3i(2, 2, 2), sdf_vals);
	CHECK(fluid->get_particle_volume() > 0.0f);
	fluid->clear_voxel_sdf_collider();
	memdelete(fluid);

	astra_voxel_destroy_planet(pid2);
	Ref<DirAccess> da = DirAccess::open(tmp_dir);
	if (da.is_valid()) {
		da->erase_contents_recursive();
	}
}

} // namespace TestAstraVoxelWater
