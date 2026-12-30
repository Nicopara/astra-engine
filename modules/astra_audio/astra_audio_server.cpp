#include "astra_audio_server.h"

#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/physics/collision_shape_3d.h"
#include "scene/resources/3d/box_shape_3d.h"
#include "scene/resources/3d/capsule_shape_3d.h"
#include "scene/resources/3d/concave_polygon_shape_3d.h"
#include "scene/resources/3d/convex_polygon_shape_3d.h"
#include "scene/resources/3d/sphere_shape_3d.h"
#include "scene/resources/mesh.h"

#include <cfloat>
#include <cmath>

AstraAudioServer *AstraAudioServer::singleton = nullptr;

AstraAudioServer::AstraAudioServer() {
	singleton = this;
}

AstraAudioServer::~AstraAudioServer() {
	shutdown();
	if (singleton == this) {
		singleton = nullptr;
	}
}

#ifdef ASTRA_AUDIO_VERCIDIUM

void AstraAudioServer::_on_world_reverb_updated(VAWorld *p_world) {
	if (singleton) {
		singleton->reverb_dirty.store(true, std::memory_order_release);
	}
}

void AstraAudioServer::_on_listener_raytracing_complete(VAEmitter *p_emitter) {
	if (singleton) {
		singleton->filters_dirty.store(true, std::memory_order_release);
	}
}

VAMaterialType AstraAudioServer::_to_va_material(Material p_mat) {
	switch (p_mat) {
		case MATERIAL_AIR: return VAMaterialAir;
		case MATERIAL_STONE: return VAMaterialRock;
		case MATERIAL_CONCRETE: return VAMaterialConcrete;
		case MATERIAL_CONCRETE_POLISHED: return VAMaterialConcretePolished;
		case MATERIAL_BRICK: return VAMaterialBrick;
		case MATERIAL_WOOD_INDOOR: return VAMaterialWoodIndoor;
		case MATERIAL_WOOD_OUTDOOR: return VAMaterialWoodOutdoor;
		case MATERIAL_DIRT: return VAMaterialDirt;
		case MATERIAL_GRASS: return VAMaterialGrass;
		case MATERIAL_GRAVEL: return VAMaterialGravel;
		case MATERIAL_SAND: return VAMaterialSand;
		case MATERIAL_MUD: return VAMaterialMud;
		case MATERIAL_SNOW: return VAMaterialSnow;
		case MATERIAL_ICE: return VAMaterialIce;
		case MATERIAL_METAL: return VAMaterialMetal;
		case MATERIAL_GLASS: return VAMaterialGlass;
		case MATERIAL_WATER: return VAMaterialWater;
		case MATERIAL_CLOTH: return VAMaterialCloth;
		case MATERIAL_GYPROCK: return VAMaterialGyprock;
		case MATERIAL_TILE: return VAMaterialTile;
		case MATERIAL_MARBLE: return VAMaterialMarble;
		case MATERIAL_FOLIAGE: return VAMaterialLeaf;
		default: return VAMaterialRock;
	}
}

VAVector AstraAudioServer::_to_va_vec(const Vector3 &p_v) {
	return { (VAFloat)p_v.x, (VAFloat)p_v.y, (VAFloat)p_v.z };
}

VAMatrix AstraAudioServer::_to_va_matrix(const Transform3D &p_xf) {
	const Basis &b = p_xf.basis;
	const Vector3 &o = p_xf.origin;
	VAMatrix m;
	m.m11 = (VAFloat)b.rows[0][0]; m.m12 = (VAFloat)b.rows[1][0]; m.m13 = (VAFloat)b.rows[2][0]; m.m14 = 0.0f;
	m.m21 = (VAFloat)b.rows[0][1]; m.m22 = (VAFloat)b.rows[1][1]; m.m23 = (VAFloat)b.rows[2][1]; m.m24 = 0.0f;
	m.m31 = (VAFloat)b.rows[0][2]; m.m32 = (VAFloat)b.rows[1][2]; m.m33 = (VAFloat)b.rows[2][2]; m.m34 = 0.0f;
	m.m41 = (VAFloat)o.x;           m.m42 = (VAFloat)o.y;           m.m43 = (VAFloat)o.z;           m.m44 = 1.0f;
	return m;
}

float AstraAudioServer::_db_to_linear(float p_db) {
	return std::pow(10.0f, p_db / 20.0f);
}

bool AstraAudioServer::initialize(
		const Vector3 &p_world_size,
		const Vector3 &p_world_center,
		bool p_enable_hrtf,
		bool p_enable_playback,
		float p_master_volume,
		const String &p_world_name) {
	MutexLock guard(lock);
	if (world != nullptr) {
		return true;
	}

	if (!va.load()) {
		return false;
	}

	world = va.WorldCreate();
	if (!world) {
		return false;
	}

	CharString name_utf8 = p_world_name.utf8();
	va.WorldSetName(world, name_utf8.get_data());
	va.WorldSetCoordinateSystem(world, VACoordinateSystemGodot);
	va.WorldSetPosition(world, _to_va_vec(p_world_center - p_world_size * 0.5f));
	va.WorldSetSize(world, _to_va_vec(p_world_size));
	va.WorldSetEpsilon(world, 0.001f);
	va.WorldSetMetersPerUnit(world, 1.0f);
	va.WorldSetInverseSpeedOfSound(world, 1.0f / 343.0f);
	va.WorldSetMaximumGroupedEAXCount(world, 4);
	int threads = MAX(1, OS::get_singleton()->get_processor_count() - 1);
	va.WorldSetMaximumConcurrencyLevel(world, threads);
	va.WorldSetRenderingEnabled(world, false);
	va.WorldSetOnReverbUpdatedCallback(world, _on_world_reverb_updated);

	listener = va.EmitterCreate();
	va.EmitterSetName(listener, "AstraListener");
	va.EmitterSetPosition(listener, _to_va_vec(listener_position));
	va.EmitterSetAffectsGroupedEAX(listener, false);
	va.EmitterSetHasRelativeReverb(listener, true);
	va.EmitterSetReverbRayCount(listener, 128);
	va.EmitterSetReverbBounceCount(listener, 4);
	va.EmitterSetOcclusionRayCount(listener, 128);
	va.EmitterSetOcclusionBounceCount(listener, 4);
	va.EmitterSetPermeationRayCount(listener, 64);
	va.EmitterSetPermeationBounceCount(listener, 2);
	va.EmitterSetOnRaytracingCompleteCallback(listener, _on_listener_raytracing_complete);
	va.WorldAddEmitter(world, listener);

	master_volume = p_master_volume;
	if (p_enable_playback) {
		playback.initialize(p_enable_hrtf, p_master_volume, 1.0f, 343.0f);
	}

	return true;
}

void AstraAudioServer::shutdown() {
	MutexLock guard(lock);
	if (!world) {
		return;
	}

	decodes.wait_all();
	pending_one_shots.clear();
	failed_stream_keys.clear();

	for (ActiveVoice &av : active_voices) {
		if (av.emitter) {
			va.EmitterRemoveTarget(listener, av.emitter);
			va.WorldRemoveEmitter(world, av.emitter);
			va.EmitterDestroy(av.emitter);
		}
		playback.destroy_source(av.source);
	}
	active_voices.clear();

	for (KeyValue<uint64_t, PersistentVoice> &kv : persistent_voices) {
		PersistentVoice &pv = kv.value;
		if (pv.emitter) {
			va.EmitterRemoveTarget(listener, pv.emitter);
			va.WorldRemoveEmitter(world, pv.emitter);
			va.EmitterDestroy(pv.emitter);
		}
		playback.destroy_source(pv.source);
	}
	persistent_voices.clear();

	for (KeyValue<uint64_t, GeometryEntry> &kv : geometries) {
		for (const PrimRecord &pr : kv.value.primitives) {
			va.WorldRemovePrimitive(world, pr.ptr);
			_destroy_primitive(pr);
		}
	}
	geometries.clear();

	if (listener) {
		va.WorldRemoveEmitter(world, listener);
		va.EmitterDestroy(listener);
		listener = nullptr;
	}

	va.WorldDestroy(world);
	world = nullptr;

	playback.shutdown();
}

void AstraAudioServer::_ensure_initialized() {
	if (!world) {
		initialize();
	}
}

void AstraAudioServer::set_master_volume(float p_volume) {
	MutexLock guard(lock);
	master_volume = MAX(0.0f, p_volume);
	playback.set_master_volume(master_volume);
}

void AstraAudioServer::update_listener(const Vector3 &p_position, const Vector3 &p_forward, const Vector3 &p_up) {
	MutexLock guard(lock);
	if (!world) {
		return;
	}
	listener_position = p_position;
	if (listener) {
		va.EmitterSetPosition(listener, _to_va_vec(p_position));
	}
	playback.update_listener(p_position, p_forward, p_up);
}

void AstraAudioServer::step() {
	uint64_t t0 = Time::get_singleton()->get_ticks_usec();
	{
		MutexLock guard(lock);
		if (!world) {
			return;
		}
		_apply_finished_decodes();
		if (listener) {
			va.EmitterSetPosition(listener, _to_va_vec(listener_position));
		}
		va.WorldUpdate(world);
		_cleanup_finished_voices();
		_sync_filters_and_reverb();
		playback.process_context();
	}
	uint64_t t1 = Time::get_singleton()->get_ticks_usec();
	last_step_us = (double)(t1 - t0);
}

void AstraAudioServer::wait_for_raytracing() {
	MutexLock guard(lock);
	if (world) {
		va.WorldWait(world);
		_sync_filters_and_reverb();
	}
}

void AstraAudioServer::_sync_filters_and_reverb() {
	if (reverb_dirty.exchange(false, std::memory_order_acq_rel) && listener) {
		VAEAXReverb *eax = va.EmitterGetEAX(listener);
		if (eax) {
			OpenALBackend::ListenerReverb reverb;
			reverb.diffusion = eax->diffusion;
			reverb.gain = eax->gain;
			reverb.gainLF = eax->gainLF;
			reverb.gainHF = eax->gainHF;
			reverb.decayTime = eax->decayTime;
			reverb.decayLFRatio = eax->decayLFRatio;
			reverb.decayHFRatio = eax->decayHFRatio;
			reverb.reflectionsDelay = eax->reflectionsDelay;
			reverb.reflectionsGain = eax->reflectionsGain;
			reverb.lateReverbGain = eax->lateReverbGain;
			reverb.lateReverbDelay = eax->lateReverbDelay;
			reverb.echoTime = eax->echoTime;
			reverb.echoDepth = eax->echoDepth;
			reverb.modulationTime = eax->modulationTime;
			reverb.modulationDepth = eax->modulationDepth;
			reverb.airAbsorptionGainHF = eax->airAbsorptionGainHF;
			reverb.hfReference = eax->hfReference;
			reverb.lfReference = eax->lfReference;
			reverb.roomRolloffFactor = eax->roomRolloffFactor;
			reverb.decayHFLimit = eax->decayHFLimit != 0;
			playback.apply_listener_reverb(reverb);
		}
	}

	if (filters_dirty.exchange(false, std::memory_order_acq_rel) && listener) {
		for (const ActiveVoice &av : active_voices) {
			if (av.emitter) {
				VALowPassFilter *flt = nullptr;
				if (va.EmitterHasRaytracedTarget(listener, av.emitter) == VA_TRUE &&
						va.EmitterGetTargetFilter(listener, av.emitter, &flt) == VA_SUCCESS && flt) {
					playback.update_source_filter(av.source, flt->gainLF, flt->gainHF);
				}
			}
		}
		for (const KeyValue<uint64_t, PersistentVoice> &kv : persistent_voices) {
			const PersistentVoice &pv = kv.value;
			if (pv.emitter) {
				VALowPassFilter *flt = nullptr;
				if (va.EmitterHasRaytracedTarget(listener, pv.emitter) == VA_TRUE &&
						va.EmitterGetTargetFilter(listener, pv.emitter, &flt) == VA_SUCCESS && flt) {
					playback.update_source_filter(pv.source, flt->gainLF, flt->gainHF);
				}
			}
		}
	}
}

void AstraAudioServer::_cleanup_finished_voices() {
	for (int i = (int)active_voices.size() - 1; i >= 0; i--) {
		ActiveVoice &av = active_voices[i];
		if (playback.is_source_finished(av.source)) {
			if (av.emitter) {
				va.EmitterRemoveTarget(listener, av.emitter);
				va.WorldRemoveEmitter(world, av.emitter);
				va.EmitterDestroy(av.emitter);
			}
			playback.destroy_source(av.source);
			active_voices.remove_at_unordered(i);
		}
	}
}

void AstraAudioServer::_destroy_primitive(const PrimRecord &p_prim) {
	if (!p_prim.ptr) {
		return;
	}
	switch (p_prim.kind) {
		case PRIM_PRISM: va.PrismPrimitiveDestroy((VAPrismPrimitive *)p_prim.ptr); break;
		case PRIM_SPHERE: va.SpherePrimitiveDestroy((VASpherePrimitive *)p_prim.ptr); break;
		case PRIM_CAPSULE: va.CapsulePrimitiveDestroy((VACapsulePrimitive *)p_prim.ptr); break;
		case PRIM_MESH: va.MeshPrimitiveDestroy((VAMeshPrimitive *)p_prim.ptr); break;
		case PRIM_VOXEL: va.VoxelPrimitiveDestroy((VAVoxelPrimitive *)p_prim.ptr); break;
	}
}

uint64_t AstraAudioServer::add_box(const Vector3 &p_center, const Vector3 &p_size, const Basis &p_rotation, Material p_material) {
	MutexLock guard(lock);
	_ensure_initialized();
	if (!world || p_material == MATERIAL_AIR) {
		return 0;
	}

	VAPrismPrimitive *prism = va.PrismPrimitiveCreate();
	if (!prism) {
		return 0;
	}
	Transform3D xf(p_rotation.orthonormalized(), p_center);
	VAMatrix mat = _to_va_matrix(xf);
	va.PrismPrimitiveSetMaterial(prism, _to_va_material(p_material));
	va.PrismPrimitiveSetSize(prism, _to_va_vec(Vector3(Math::abs(p_size.x), Math::abs(p_size.y), Math::abs(p_size.z))));
	va.PrismPrimitiveSetTransform(prism, &mat);
	va.WorldAddPrimitive(world, prism);

	uint64_t id = next_geometry_id++;
	GeometryEntry entry;
	entry.id = id;
	entry.primitives.push_back({ PRIM_PRISM, prism });
	geometries.insert(id, entry);
	return id;
}

uint64_t AstraAudioServer::add_voxel_chunk_mesh(const PackedVector3Array &p_triangle_vertices, const Transform3D &p_transform, Material p_material) {
	MutexLock guard(lock);
	_ensure_initialized();
	if (!world || p_material == MATERIAL_AIR) {
		return 0;
	}

	int tri_count = p_triangle_vertices.size() / 3;
	if (tri_count <= 0) {
		return 0;
	}

	int vert_count = tri_count * 3;
	LocalVector<VAVector> verts;
	verts.resize(vert_count);
	VAVector min_b = { FLT_MAX, FLT_MAX, FLT_MAX };
	VAVector max_b = { -FLT_MAX, -FLT_MAX, -FLT_MAX };

	const Vector3 *src = p_triangle_vertices.ptr();
	for (int i = 0; i < vert_count; i++) {
		VAVector vv = _to_va_vec(src[i]);
		verts[i] = vv;
		min_b.x = MIN(min_b.x, vv.x); min_b.y = MIN(min_b.y, vv.y); min_b.z = MIN(min_b.z, vv.z);
		max_b.x = MAX(max_b.x, vv.x); max_b.y = MAX(max_b.y, vv.y); max_b.z = MAX(max_b.z, vv.z);
	}

	VAMatrix mat = _to_va_matrix(p_transform);
	VAMeshPrimitive *mesh_prim = nullptr;
	if (va.MeshPrimitiveCreate(_to_va_material(p_material), verts.ptr(), vert_count, min_b, max_b, &mat, &mesh_prim) != VA_SUCCESS || !mesh_prim) {
		return 0;
	}
	va.WorldAddPrimitive(world, mesh_prim);

	uint64_t id = next_geometry_id++;
	GeometryEntry entry;
	entry.id = id;
	entry.primitives.push_back({ PRIM_MESH, mesh_prim });
	geometries.insert(id, entry);
	return id;
}

uint64_t AstraAudioServer::add_voxel_grid(int p_width, int p_height, int p_depth, float p_voxel_scale, const Transform3D &p_transform) {
	MutexLock guard(lock);
	_ensure_initialized();
	if (!world || p_width <= 0 || p_height <= 0 || p_depth <= 0) {
		return 0;
	}

	VAVoxelPrimitive *vp = va.VoxelPrimitiveCreate(p_width, p_height, p_depth);
	if (!vp) {
		return 0;
	}
	Transform3D unscaled(p_transform.basis.orthonormalized(), p_transform.origin);
	VAMatrix mat = _to_va_matrix(unscaled);
	va.VoxelPrimitiveSetMaterial(vp, VAMaterialRock);
	va.VoxelPrimitiveSetScale(vp, MAX(0.01f, p_voxel_scale));
	va.VoxelPrimitiveSetTransform(vp, &mat);
	va.WorldAddPrimitive(world, vp);

	uint64_t id = next_geometry_id++;
	GeometryEntry entry;
	entry.id = id;
	entry.primitives.push_back({ PRIM_VOXEL, vp });
	geometries.insert(id, entry);
	return id;
}

bool AstraAudioServer::set_voxel(uint64_t p_handle, int p_x, int p_y, int p_z, Material p_material, bool p_commit) {
	MutexLock guard(lock);
	GeometryEntry *entry = geometries.getptr(p_handle);
	if (!entry || entry->primitives.is_empty() || entry->primitives[0].kind != PRIM_VOXEL) {
		return false;
	}
	VAVoxelPrimitive *vp = (VAVoxelPrimitive *)entry->primitives[0].ptr;
	if (va.VoxelPrimitiveSetVoxel(vp, p_x, p_y, p_z, _to_va_material(p_material)) != VA_SUCCESS) {
		return false;
	}
	if (p_commit) {
		va.VoxelPrimitiveSetDataDirty(vp);
	}
	return true;
}

bool AstraAudioServer::set_voxels_bulk(uint64_t p_handle, const PackedInt32Array &p_materials, bool p_commit) {
	MutexLock guard(lock);
	GeometryEntry *entry = geometries.getptr(p_handle);
	if (!entry || entry->primitives.is_empty() || entry->primitives[0].kind != PRIM_VOXEL) {
		return false;
	}
	VAVoxelPrimitive *vp = (VAVoxelPrimitive *)entry->primitives[0].ptr;
	int w = 0, h = 0, d = 0;
	if (va.VoxelPrimitiveGetSize(vp, &w, &h, &d) != VA_SUCCESS) {
		return false;
	}
	int64_t total = (int64_t)w * h * d;
	if (p_materials.size() < total) {
		return false;
	}
	VAMaterialType *dst = va.VoxelPrimitiveGetVoxelData(vp);
	if (!dst) {
		return false;
	}
	const int32_t *src = p_materials.ptr();
	for (int64_t i = 0; i < total; i++) {
		dst[i] = _to_va_material((Material)src[i]);
	}
	if (p_commit) {
		va.VoxelPrimitiveSetDataDirty(vp);
	}
	return true;
}

void AstraAudioServer::_collect_node_primitives(Node *p_node, Material p_mat, bool p_recursive, LocalVector<PrimRecord> &r_out) {
	if (!p_node || p_mat == MATERIAL_AIR) {
		return;
	}

	if (CollisionShape3D *cs = Object::cast_to<CollisionShape3D>(p_node)) {
		if (!cs->is_disabled() && cs->get_shape().is_valid()) {
			Ref<Shape3D> shape = cs->get_shape();
			Transform3D xf = cs->get_global_transform();
			Vector3 scale = xf.basis.get_scale();
			Transform3D unscaled(xf.basis.orthonormalized(), xf.origin);

			if (BoxShape3D *box = Object::cast_to<BoxShape3D>(shape.ptr())) {
				VAPrismPrimitive *p = va.PrismPrimitiveCreate();
				Vector3 sz = box->get_size();
				VAMatrix m = _to_va_matrix(unscaled);
				va.PrismPrimitiveSetMaterial(p, _to_va_material(p_mat));
				va.PrismPrimitiveSetSize(p, _to_va_vec(Vector3(Math::abs(sz.x * scale.x), Math::abs(sz.y * scale.y), Math::abs(sz.z * scale.z))));
				va.PrismPrimitiveSetTransform(p, &m);
				r_out.push_back({ PRIM_PRISM, p });
			} else if (SphereShape3D *sph = Object::cast_to<SphereShape3D>(shape.ptr())) {
				VASpherePrimitive *s = va.SpherePrimitiveCreate();
				float max_s = MAX(Math::abs(scale.x), MAX(Math::abs(scale.y), Math::abs(scale.z)));
				va.SpherePrimitiveSetMaterial(s, _to_va_material(p_mat));
				va.SpherePrimitiveSetCenter(s, _to_va_vec(unscaled.origin));
				va.SpherePrimitiveSetRadius(s, sph->get_radius() * max_s);
				r_out.push_back({ PRIM_SPHERE, s });
			} else if (CapsuleShape3D *cap = Object::cast_to<CapsuleShape3D>(shape.ptr())) {
				VACapsulePrimitive *c = va.CapsulePrimitiveCreate();
				float r_scale = MAX(Math::abs(scale.x), Math::abs(scale.z));
				float r = cap->get_radius() * r_scale;
				float h = cap->get_height() * Math::abs(scale.y);
				VAMatrix m = _to_va_matrix(unscaled);
				va.CapsulePrimitiveSetMaterial(c, _to_va_material(p_mat));
				va.CapsulePrimitiveSetRadius(c, r);
				va.CapsulePrimitiveSetLength(c, MAX(0.0f, h - 2.0f * r));
				va.CapsulePrimitiveSetTransform(c, &m);
				r_out.push_back({ PRIM_CAPSULE, c });
			} else if (ConcavePolygonShape3D *concave = Object::cast_to<ConcavePolygonShape3D>(shape.ptr())) {
				Vector<Vector3> faces = concave->get_faces();
				int vert_count = (faces.size() / 3) * 3;
				if (vert_count >= 3) {
					LocalVector<VAVector> verts;
					verts.resize(vert_count);
					VAVector min_b = { FLT_MAX, FLT_MAX, FLT_MAX };
					VAVector max_b = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
					for (int i = 0; i < vert_count; i++) {
						VAVector vv = _to_va_vec(faces[i]);
						verts[i] = vv;
						min_b.x = MIN(min_b.x, vv.x); min_b.y = MIN(min_b.y, vv.y); min_b.z = MIN(min_b.z, vv.z);
						max_b.x = MAX(max_b.x, vv.x); max_b.y = MAX(max_b.y, vv.y); max_b.z = MAX(max_b.z, vv.z);
					}
					VAMatrix m = _to_va_matrix(xf);
					VAMeshPrimitive *mp = nullptr;
					if (va.MeshPrimitiveCreate(_to_va_material(p_mat), verts.ptr(), vert_count, min_b, max_b, &m, &mp) == VA_SUCCESS && mp) {
						r_out.push_back({ PRIM_MESH, mp });
					}
				}
			} else {
				Ref<ArrayMesh> dbg = shape->get_debug_mesh();
				if (dbg.is_valid() && dbg->get_surface_count() > 0) {
					Vector<Vector3> verts_vec;
					for (int si = 0; si < dbg->get_surface_count(); si++) {
						Array arrays = dbg->surface_get_arrays(si);
						if (arrays.size() <= Mesh::ARRAY_VERTEX) {
							continue;
						}
						PackedVector3Array sv = arrays[Mesh::ARRAY_VERTEX];
						Variant idx_var = arrays[Mesh::ARRAY_INDEX];
						if (idx_var.get_type() == Variant::NIL) {
							for (int i = 0; i + 2 < sv.size(); i += 3) {
								verts_vec.push_back(sv[i]);
								verts_vec.push_back(sv[i + 1]);
								verts_vec.push_back(sv[i + 2]);
							}
						} else {
							PackedInt32Array idx = idx_var;
							for (int i = 0; i + 2 < idx.size(); i += 3) {
								verts_vec.push_back(sv[idx[i]]);
								verts_vec.push_back(sv[idx[i + 1]]);
								verts_vec.push_back(sv[idx[i + 2]]);
							}
						}
					}
					if (verts_vec.size() >= 3) {
						LocalVector<VAVector> verts;
						verts.resize(verts_vec.size());
						VAVector min_b = { FLT_MAX, FLT_MAX, FLT_MAX };
						VAVector max_b = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
						for (int i = 0; i < verts_vec.size(); i++) {
							VAVector vv = _to_va_vec(verts_vec[i]);
							verts[i] = vv;
							min_b.x = MIN(min_b.x, vv.x); min_b.y = MIN(min_b.y, vv.y); min_b.z = MIN(min_b.z, vv.z);
							max_b.x = MAX(max_b.x, vv.x); max_b.y = MAX(max_b.y, vv.y); max_b.z = MAX(max_b.z, vv.z);
						}
						VAMatrix m = _to_va_matrix(xf);
						VAMeshPrimitive *mp = nullptr;
						if (va.MeshPrimitiveCreate(_to_va_material(p_mat), verts.ptr(), verts.size(), min_b, max_b, &m, &mp) == VA_SUCCESS && mp) {
							r_out.push_back({ PRIM_MESH, mp });
						}
					}
				}
			}
		}
	} else if (MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(p_node)) {
		Ref<Mesh> mesh = mi->get_mesh();
		if (mesh.is_valid()) {
			Transform3D xf = mi->get_global_transform();
			Vector<Vector3> verts_vec;
			for (int si = 0; si < mesh->get_surface_count(); si++) {
				if (mesh->surface_get_primitive_type(si) != Mesh::PRIMITIVE_TRIANGLES) {
					continue;
				}
				Array arrays = mesh->surface_get_arrays(si);
				if (arrays.size() <= Mesh::ARRAY_VERTEX) {
					continue;
				}
				PackedVector3Array sv = arrays[Mesh::ARRAY_VERTEX];
				Variant idx_var = arrays[Mesh::ARRAY_INDEX];
				if (idx_var.get_type() == Variant::NIL) {
					for (int i = 0; i + 2 < sv.size(); i += 3) {
						verts_vec.push_back(sv[i]);
						verts_vec.push_back(sv[i + 1]);
						verts_vec.push_back(sv[i + 2]);
					}
				} else {
					PackedInt32Array idx = idx_var;
					for (int i = 0; i + 2 < idx.size(); i += 3) {
						int i0 = idx[i], i1 = idx[i + 1], i2 = idx[i + 2];
						if (i0 < sv.size() && i1 < sv.size() && i2 < sv.size()) {
							verts_vec.push_back(sv[i0]);
							verts_vec.push_back(sv[i1]);
							verts_vec.push_back(sv[i2]);
						}
					}
				}
			}
			if (verts_vec.size() >= 3) {
				LocalVector<VAVector> verts;
				verts.resize(verts_vec.size());
				VAVector min_b = { FLT_MAX, FLT_MAX, FLT_MAX };
				VAVector max_b = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
				for (int i = 0; i < verts_vec.size(); i++) {
					VAVector vv = _to_va_vec(verts_vec[i]);
					verts[i] = vv;
					min_b.x = MIN(min_b.x, vv.x); min_b.y = MIN(min_b.y, vv.y); min_b.z = MIN(min_b.z, vv.z);
					max_b.x = MAX(max_b.x, vv.x); max_b.y = MAX(max_b.y, vv.y); max_b.z = MAX(max_b.z, vv.z);
				}
				VAMatrix m = _to_va_matrix(xf);
				VAMeshPrimitive *mp = nullptr;
				if (va.MeshPrimitiveCreate(_to_va_material(p_mat), verts.ptr(), verts.size(), min_b, max_b, &m, &mp) == VA_SUCCESS && mp) {
					r_out.push_back({ PRIM_MESH, mp });
				}
			}
		}
	}

	if (!p_recursive) {
		return;
	}
	int child_count = p_node->get_child_count();
	for (int i = 0; i < child_count; i++) {
		_collect_node_primitives(p_node->get_child(i), p_mat, true, r_out);
	}
}

uint64_t AstraAudioServer::add_collider(Node *p_root, Material p_material, bool p_recursive) {
	MutexLock guard(lock);
	_ensure_initialized();
	if (!world || !p_root || p_material == MATERIAL_AIR) {
		return 0;
	}

	LocalVector<PrimRecord> prims;
	_collect_node_primitives(p_root, p_material, p_recursive, prims);
	if (prims.is_empty()) {
		return 0;
	}

	for (const PrimRecord &pr : prims) {
		va.WorldAddPrimitive(world, pr.ptr);
	}

	uint64_t id = next_geometry_id++;
	GeometryEntry entry;
	entry.id = id;
	entry.primitives = prims;
	geometries.insert(id, entry);
	return id;
}

void AstraAudioServer::update_geometry_transform(uint64_t p_handle, const Transform3D &p_transform) {
	MutexLock guard(lock);
	GeometryEntry *entry = geometries.getptr(p_handle);
	if (!entry) {
		return;
	}
	Transform3D unscaled(p_transform.basis.orthonormalized(), p_transform.origin);
	VAMatrix m_unscaled = _to_va_matrix(unscaled);
	VAMatrix m_full = _to_va_matrix(p_transform);
	for (const PrimRecord &pr : entry->primitives) {
		switch (pr.kind) {
			case PRIM_PRISM: va.PrismPrimitiveSetTransform((VAPrismPrimitive *)pr.ptr, &m_unscaled); break;
			case PRIM_CAPSULE: va.CapsulePrimitiveSetTransform((VACapsulePrimitive *)pr.ptr, &m_unscaled); break;
			case PRIM_VOXEL: va.VoxelPrimitiveSetTransform((VAVoxelPrimitive *)pr.ptr, &m_unscaled); break;
			case PRIM_MESH: va.MeshPrimitiveSetTransform((VAMeshPrimitive *)pr.ptr, &m_full); break;
			case PRIM_SPHERE: va.SpherePrimitiveSetCenter((VASpherePrimitive *)pr.ptr, _to_va_vec(p_transform.origin)); break;
		}
	}
}

void AstraAudioServer::remove_geometry(uint64_t p_handle) {
	MutexLock guard(lock);
	GeometryEntry *entry = geometries.getptr(p_handle);
	if (!entry) {
		return;
	}
	if (world) {
		for (const PrimRecord &pr : entry->primitives) {
			va.WorldRemovePrimitive(world, pr.ptr);
			_destroy_primitive(pr);
		}
	}
	geometries.erase(p_handle);
}

bool AstraAudioServer::play_one_shot(
		const Ref<AudioStream> &p_stream,
		const Vector3 &p_position,
		float p_volume_db,
		float p_pitch_scale,
		float p_min_distance,
		float p_max_distance) {
	MutexLock guard(lock);
	_ensure_initialized();
	if (!world || !playback.is_available() || p_stream.is_null()) {
		return false;
	}

	String key;
	const uint32_t buf = _stream_buffer_or_decode(p_stream, key);
	if (buf == 0) {
		if (!decodes.is_pending(key)) {
			return false; // The stream can't be decoded.
		}
		// First play: the stream decodes on a worker thread and the sound starts when it is done (step()).
		int waiting = 0;
		for (const PendingOneShot &ps : pending_one_shots) {
			waiting += ps.key == key ? 1 : 0;
		}
		if (waiting < PENDING_ONE_SHOTS_PER_STREAM) {
			PendingOneShot ps;
			ps.key = key;
			ps.position = p_position;
			ps.volume_db = p_volume_db;
			ps.pitch_scale = p_pitch_scale;
			ps.min_distance = p_min_distance;
			ps.max_distance = p_max_distance;
			ps.requested_usec = Time::get_singleton()->get_ticks_usec();
			pending_one_shots.push_back(ps);
		}
		return true;
	}
	return _spawn_one_shot(buf, p_position, p_volume_db, p_pitch_scale, p_min_distance, p_max_distance);
}

bool AstraAudioServer::_spawn_one_shot(uint32_t p_buffer, const Vector3 &p_position, float p_volume_db, float p_pitch_scale, float p_min_distance, float p_max_distance) {
	VAEmitter *em = va.EmitterCreate();
	va.EmitterSetPosition(em, _to_va_vec(p_position));
	va.EmitterSetOcclusionRayCount(em, 64);
	va.EmitterSetOcclusionBounceCount(em, 3);
	va.WorldAddEmitter(world, em);
	if (listener) {
		va.EmitterAddTarget(listener, em);
	}

	OpenALBackend::SourceHandle src;
	if (!playback.spawn_one_shot(p_buffer, p_position, _db_to_linear(p_volume_db), p_pitch_scale, p_min_distance, p_max_distance, 1.0f, 1.0f, src)) {
		va.EmitterRemoveTarget(listener, em);
		va.WorldRemoveEmitter(world, em);
		va.EmitterDestroy(em);
		return false;
	}

	ActiveVoice av;
	av.emitter = em;
	av.source = src;
	av.position = p_position;
	active_voices.push_back(av);
	total_plays++;
	return true;
}

// The buffer of p_stream if it is decoded; otherwise starts its decode on a worker thread (once) and returns 0.
// Called under lock. The decode never runs here: a long stream would hold the lock, and the caller, for its length.
uint32_t AstraAudioServer::_stream_buffer_or_decode(const Ref<AudioStream> &p_stream, String &r_key) {
	r_key = AstraAudioDecodeQueue::stream_key(p_stream);
	if (r_key.is_empty()) {
		return 0;
	}
	const uint32_t buf = playback.find_stream_buffer(r_key);
	if (buf != 0 || failed_stream_keys.has(r_key) || !playback.is_available()) {
		return buf;
	}
	decodes.request(r_key, p_stream, AstraAudioDecodeQueue::current_mix_rate());
	return 0;
}

// Called under lock from step(): uploads the decodes that finished (alBufferData) and starts what waited for them.
void AstraAudioServer::_apply_finished_decodes() {
	if (decodes.get_pending_count() == 0) {
		return;
	}
	LocalVector<AstraAudioDecodeQueue::Result> finished;
	decodes.take_finished(finished);
	if (finished.is_empty()) {
		return;
	}
	const uint64_t now = Time::get_singleton()->get_ticks_usec();
	for (AstraAudioDecodeQueue::Result &r : finished) {
		const uint32_t buf = r.pcm.is_empty() ? 0 : playback.create_stream_buffer(r.key, r.pcm.ptr(), r.pcm.size(), r.mix_rate);
		if (buf == 0) {
			failed_stream_keys.insert(r.key);
		}
		for (int i = (int)pending_one_shots.size() - 1; i >= 0; i--) {
			if (pending_one_shots[i].key != r.key) {
				continue;
			}
			const PendingOneShot ps = pending_one_shots[i];
			pending_one_shots.remove_at(i);
			if (buf != 0 && now - ps.requested_usec <= PENDING_ONE_SHOT_MAX_WAIT_USEC) {
				_spawn_one_shot(buf, ps.position, ps.volume_db, ps.pitch_scale, ps.min_distance, ps.max_distance);
			}
		}
		for (KeyValue<uint64_t, PersistentVoice> &kv : persistent_voices) {
			PersistentVoice &pv = kv.value;
			if (pv.pending_key != r.key) {
				continue;
			}
			pv.pending_key = String();
			if (buf != 0) {
				playback.set_source_buffer(pv.source, buf, pv.looping);
				if (pv.play_when_ready) {
					playback.play_source(pv.source);
				}
			}
			pv.play_when_ready = false;
		}
	}
}

bool AstraAudioServer::prewarm_stream(const Ref<AudioStream> &p_stream) {
	MutexLock guard(lock);
	_ensure_initialized();
	String key;
	return _stream_buffer_or_decode(p_stream, key) != 0;
}

bool AstraAudioServer::is_stream_ready(const Ref<AudioStream> &p_stream) {
	MutexLock guard(lock);
	_apply_finished_decodes();
	return playback.find_stream_buffer(AstraAudioDecodeQueue::stream_key(p_stream)) != 0;
}

int AstraAudioServer::get_pending_decode_count() {
	MutexLock guard(lock);
	return decodes.get_pending_count();
}

bool AstraAudioServer::play_one_shot_pcm(
		const PackedByteArray &p_pcm16_bytes,
		int p_channels,
		int p_sample_rate,
		const Vector3 &p_position,
		float p_volume_db,
		float p_pitch_scale,
		float p_min_distance,
		float p_max_distance) {
	MutexLock guard(lock);
	_ensure_initialized();
	if (!world || !playback.is_available() || p_pcm16_bytes.is_empty()) {
		return false;
	}

	uint32_t buf = playback.create_pcm_buffer(p_pcm16_bytes.ptr(), p_pcm16_bytes.size(), p_channels, p_sample_rate);
	if (buf == 0) {
		return false;
	}

	VAEmitter *em = va.EmitterCreate();
	va.EmitterSetPosition(em, _to_va_vec(p_position));
	va.EmitterSetOcclusionRayCount(em, 64);
	va.EmitterSetOcclusionBounceCount(em, 3);
	va.WorldAddEmitter(world, em);
	if (listener) {
		va.EmitterAddTarget(listener, em);
	}

	OpenALBackend::SourceHandle src;
	if (!playback.spawn_one_shot(buf, p_position, _db_to_linear(p_volume_db), p_pitch_scale, p_min_distance, p_max_distance, 1.0f, 1.0f, src)) {
		va.EmitterRemoveTarget(listener, em);
		va.WorldRemoveEmitter(world, em);
		va.EmitterDestroy(em);
		return false;
	}

	ActiveVoice av;
	av.emitter = em;
	av.source = src;
	av.position = p_position;
	active_voices.push_back(av);
	total_plays++;
	return true;
}

uint64_t AstraAudioServer::create_voice(
		const Vector3 &p_position,
		bool p_loop,
		float p_volume_db,
		float p_pitch_scale,
		float p_min_distance,
		float p_max_distance) {
	MutexLock guard(lock);
	_ensure_initialized();
	if (!world) {
		return 0;
	}

	VAEmitter *em = va.EmitterCreate();
	va.EmitterSetPosition(em, _to_va_vec(p_position));
	va.EmitterSetOcclusionRayCount(em, 64);
	va.EmitterSetOcclusionBounceCount(em, 3);
	va.WorldAddEmitter(world, em);
	if (listener) {
		va.EmitterAddTarget(listener, em);
	}

	PersistentVoice pv;
	pv.id = next_voice_id++;
	pv.emitter = em;
	pv.position = p_position;
	pv.gain_linear = _db_to_linear(p_volume_db);
	pv.pitch_scale = p_pitch_scale;
	pv.min_distance = p_min_distance;
	pv.max_distance = p_max_distance;
	pv.looping = p_loop;
	playback.create_persistent_source(0, p_position, p_loop, pv.gain_linear, p_pitch_scale, p_min_distance, p_max_distance, pv.source);

	persistent_voices.insert(pv.id, pv);
	return pv.id;
}

void AstraAudioServer::set_voice_stream(uint64_t p_voice_handle, const Ref<AudioStream> &p_stream, bool p_loop) {
	MutexLock guard(lock);
	PersistentVoice *pv = persistent_voices.getptr(p_voice_handle);
	if (!pv) {
		return;
	}
	pv->looping = p_loop;
	pv->pending_key = String();
	pv->play_when_ready = false;
	String key;
	const uint32_t buf = p_stream.is_valid() ? _stream_buffer_or_decode(p_stream, key) : 0;
	playback.set_source_buffer(pv->source, buf, p_loop);
	if (buf == 0 && p_stream.is_valid() && decodes.is_pending(key)) {
		// Decoding on a worker thread; step() sets the buffer (and plays, if play_voice came meanwhile).
		pv->pending_key = key;
	}
}

void AstraAudioServer::update_voice(uint64_t p_voice_handle, const Vector3 &p_position, float p_volume_db, float p_pitch_scale, float p_max_distance) {
	MutexLock guard(lock);
	PersistentVoice *pv = persistent_voices.getptr(p_voice_handle);
	if (!pv) {
		return;
	}
	pv->position = p_position;
	pv->gain_linear = _db_to_linear(p_volume_db);
	pv->pitch_scale = p_pitch_scale;
	pv->max_distance = p_max_distance;
	if (pv->emitter) {
		va.EmitterSetPosition(pv->emitter, _to_va_vec(p_position));
	}
	playback.update_source(pv->source, p_position, pv->gain_linear, p_pitch_scale, p_max_distance);
}

void AstraAudioServer::play_voice(uint64_t p_voice_handle) {
	MutexLock guard(lock);
	PersistentVoice *pv = persistent_voices.getptr(p_voice_handle);
	if (!pv) {
		return;
	}
	if (!pv->pending_key.is_empty()) {
		pv->play_when_ready = true;
	} else {
		playback.play_source(pv->source);
	}
	total_plays++;
}

void AstraAudioServer::stop_voice(uint64_t p_voice_handle) {
	MutexLock guard(lock);
	PersistentVoice *pv = persistent_voices.getptr(p_voice_handle);
	if (!pv) {
		return;
	}
	pv->play_when_ready = false;
	playback.stop_source(pv->source);
}

bool AstraAudioServer::is_voice_playing(uint64_t p_voice_handle) const {
	const PersistentVoice *pv = persistent_voices.getptr(p_voice_handle);
	if (!pv) {
		return false;
	}
	// A voice waiting for its stream's decode counts as playing: it starts as soon as the decode is done.
	return pv->play_when_ready || playback.is_source_playing(pv->source);
}

void AstraAudioServer::destroy_voice(uint64_t p_voice_handle) {
	MutexLock guard(lock);
	PersistentVoice *pv = persistent_voices.getptr(p_voice_handle);
	if (!pv) {
		return;
	}
	if (world && pv->emitter) {
		va.EmitterRemoveTarget(listener, pv->emitter);
		va.WorldRemoveEmitter(world, pv->emitter);
		va.EmitterDestroy(pv->emitter);
	}
	playback.destroy_source(pv->source);
	persistent_voices.erase(p_voice_handle);
}

Dictionary AstraAudioServer::query_muffling(const Vector3 &p_source_position, bool p_wait_for_raytrace) {
	MutexLock guard(lock);
	Dictionary out;
	out["gain_lf"] = 1.0f;
	out["gain_hf"] = 1.0f;
	out["raytraced"] = false;

	_ensure_initialized();
	if (!world || !listener) {
		return out;
	}

	VAEmitter *probe = va.EmitterCreate();
	va.EmitterSetPosition(probe, _to_va_vec(p_source_position));
	va.EmitterSetOcclusionRayCount(probe, 128);
	va.EmitterSetOcclusionBounceCount(probe, 4);
	va.EmitterSetPermeationRayCount(probe, 64);
	va.EmitterSetPermeationBounceCount(probe, 2);
	va.WorldAddEmitter(world, probe);
	va.EmitterAddTarget(listener, probe);

	va.WorldUpdate(world);
	if (p_wait_for_raytrace) {
		va.WorldWait(world);
	}

	VALowPassFilter *flt = nullptr;
	if (va.EmitterHasRaytracedTarget(listener, probe) == VA_TRUE &&
			va.EmitterGetTargetFilter(listener, probe, &flt) == VA_SUCCESS && flt) {
		out["gain_lf"] = flt->gainLF;
		out["gain_hf"] = flt->gainHF;
		out["raytraced"] = true;
	}

	va.EmitterRemoveTarget(listener, probe);
	va.WorldRemoveEmitter(world, probe);
	va.EmitterDestroy(probe);
	return out;
}

Dictionary AstraAudioServer::get_stats() const {
	Dictionary d;
	d["is_initialized"] = is_initialized();
	d["is_playback_active"] = is_playback_active();
	d["hrtf_enabled"] = is_hrtf_enabled();
	d["active_geometry_count"] = (int)geometries.size();
	d["active_voice_count"] = (int)(active_voices.size() + persistent_voices.size());
	d["total_plays"] = (int64_t)total_plays;
	d["last_raytrace_update_us"] = last_step_us;
	d["last_raytrace_time_ms"] = (world && va.loaded) ? va.WorldGetRaytracingTime(world) * 1000.0 : 0.0;
	return d;
}

#else // !ASTRA_AUDIO_VERCIDIUM

bool AstraAudioServer::initialize(const Vector3 &p_world_size, const Vector3 &p_world_center, bool p_enable_hrtf, bool p_enable_playback, float p_master_volume, const String &p_world_name) {
	return false;
}

void AstraAudioServer::shutdown() {
}

void AstraAudioServer::set_master_volume(float p_volume) {
	master_volume = MAX(0.0f, p_volume);
}

void AstraAudioServer::update_listener(const Vector3 &p_position, const Vector3 &p_forward, const Vector3 &p_up) {
}

void AstraAudioServer::step() {
}

void AstraAudioServer::wait_for_raytracing() {
}

uint64_t AstraAudioServer::add_box(const Vector3 &p_center, const Vector3 &p_size, const Basis &p_rotation, Material p_material) {
	return 0;
}

uint64_t AstraAudioServer::add_voxel_chunk_mesh(const PackedVector3Array &p_triangle_vertices, const Transform3D &p_transform, Material p_material) {
	return 0;
}

uint64_t AstraAudioServer::add_voxel_grid(int p_width, int p_height, int p_depth, float p_voxel_scale, const Transform3D &p_transform) {
	return 0;
}

bool AstraAudioServer::set_voxel(uint64_t p_handle, int p_x, int p_y, int p_z, Material p_material, bool p_commit) {
	return false;
}

bool AstraAudioServer::set_voxels_bulk(uint64_t p_handle, const PackedInt32Array &p_materials, bool p_commit) {
	return false;
}

uint64_t AstraAudioServer::add_collider(Node *p_root, Material p_material, bool p_recursive) {
	return 0;
}

void AstraAudioServer::update_geometry_transform(uint64_t p_handle, const Transform3D &p_transform) {
}

void AstraAudioServer::remove_geometry(uint64_t p_handle) {
}

bool AstraAudioServer::play_one_shot(const Ref<AudioStream> &p_stream, const Vector3 &p_position, float p_volume_db, float p_pitch_scale, float p_min_distance, float p_max_distance) {
	return false;
}

bool AstraAudioServer::play_one_shot_pcm(const PackedByteArray &p_pcm16_bytes, int p_channels, int p_sample_rate, const Vector3 &p_position, float p_volume_db, float p_pitch_scale, float p_min_distance, float p_max_distance) {
	return false;
}

uint64_t AstraAudioServer::create_voice(const Vector3 &p_position, bool p_loop, float p_volume_db, float p_pitch_scale, float p_min_distance, float p_max_distance) {
	return 0;
}

void AstraAudioServer::set_voice_stream(uint64_t p_voice_handle, const Ref<AudioStream> &p_stream, bool p_loop) {
}

void AstraAudioServer::update_voice(uint64_t p_voice_handle, const Vector3 &p_position, float p_volume_db, float p_pitch_scale, float p_max_distance) {
}

void AstraAudioServer::play_voice(uint64_t p_voice_handle) {
}

void AstraAudioServer::stop_voice(uint64_t p_voice_handle) {
}

bool AstraAudioServer::is_voice_playing(uint64_t p_voice_handle) const {
	return false;
}

void AstraAudioServer::destroy_voice(uint64_t p_voice_handle) {
}

bool AstraAudioServer::prewarm_stream(const Ref<AudioStream> &p_stream) {
	return false;
}

bool AstraAudioServer::is_stream_ready(const Ref<AudioStream> &p_stream) {
	return false;
}

int AstraAudioServer::get_pending_decode_count() {
	return 0;
}

Dictionary AstraAudioServer::query_muffling(const Vector3 &p_source_position, bool p_wait_for_raytrace) {
	Dictionary out;
	out["gain_lf"] = 1.0f;
	out["gain_hf"] = 1.0f;
	out["raytraced"] = false;
	return out;
}

Dictionary AstraAudioServer::get_stats() const {
	return Dictionary();
}

#endif // ASTRA_AUDIO_VERCIDIUM

void AstraAudioServer::_bind_methods() {
	BIND_ENUM_CONSTANT(MATERIAL_AIR);
	BIND_ENUM_CONSTANT(MATERIAL_STONE);
	BIND_ENUM_CONSTANT(MATERIAL_CONCRETE);
	BIND_ENUM_CONSTANT(MATERIAL_CONCRETE_POLISHED);
	BIND_ENUM_CONSTANT(MATERIAL_BRICK);
	BIND_ENUM_CONSTANT(MATERIAL_WOOD_INDOOR);
	BIND_ENUM_CONSTANT(MATERIAL_WOOD_OUTDOOR);
	BIND_ENUM_CONSTANT(MATERIAL_DIRT);
	BIND_ENUM_CONSTANT(MATERIAL_GRASS);
	BIND_ENUM_CONSTANT(MATERIAL_GRAVEL);
	BIND_ENUM_CONSTANT(MATERIAL_SAND);
	BIND_ENUM_CONSTANT(MATERIAL_MUD);
	BIND_ENUM_CONSTANT(MATERIAL_SNOW);
	BIND_ENUM_CONSTANT(MATERIAL_ICE);
	BIND_ENUM_CONSTANT(MATERIAL_METAL);
	BIND_ENUM_CONSTANT(MATERIAL_GLASS);
	BIND_ENUM_CONSTANT(MATERIAL_WATER);
	BIND_ENUM_CONSTANT(MATERIAL_CLOTH);
	BIND_ENUM_CONSTANT(MATERIAL_GYPROCK);
	BIND_ENUM_CONSTANT(MATERIAL_TILE);
	BIND_ENUM_CONSTANT(MATERIAL_MARBLE);
	BIND_ENUM_CONSTANT(MATERIAL_FOLIAGE);

	ClassDB::bind_method(D_METHOD("initialize", "world_size", "world_center", "enable_hrtf", "enable_playback", "master_volume", "world_name"),
			&AstraAudioServer::initialize,
			DEFVAL(Vector3(512, 256, 512)),
			DEFVAL(Vector3()),
			DEFVAL(true),
			DEFVAL(true),
			DEFVAL(1.0f),
			DEFVAL("AstraAudioWorld"));
	ClassDB::bind_method(D_METHOD("shutdown"), &AstraAudioServer::shutdown);
	ClassDB::bind_method(D_METHOD("is_initialized"), &AstraAudioServer::is_initialized);
	ClassDB::bind_method(D_METHOD("is_playback_active"), &AstraAudioServer::is_playback_active);
	ClassDB::bind_method(D_METHOD("is_hrtf_enabled"), &AstraAudioServer::is_hrtf_enabled);

	ClassDB::bind_method(D_METHOD("set_master_volume", "volume"), &AstraAudioServer::set_master_volume);
	ClassDB::bind_method(D_METHOD("get_master_volume"), &AstraAudioServer::get_master_volume);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "master_volume"), "set_master_volume", "get_master_volume");

	ClassDB::bind_method(D_METHOD("update_listener", "position", "forward", "up"), &AstraAudioServer::update_listener);
	ClassDB::bind_method(D_METHOD("step"), &AstraAudioServer::step);
	ClassDB::bind_method(D_METHOD("wait_for_raytracing"), &AstraAudioServer::wait_for_raytracing);

	ClassDB::bind_method(D_METHOD("add_box", "center", "size", "rotation", "material"), &AstraAudioServer::add_box);
	ClassDB::bind_method(D_METHOD("add_voxel_chunk_mesh", "triangle_vertices", "transform", "material"), &AstraAudioServer::add_voxel_chunk_mesh);
	ClassDB::bind_method(D_METHOD("add_voxel_grid", "width", "height", "depth", "voxel_scale", "transform"), &AstraAudioServer::add_voxel_grid);
	ClassDB::bind_method(D_METHOD("set_voxel", "handle", "x", "y", "z", "material", "commit"), &AstraAudioServer::set_voxel, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("set_voxels_bulk", "handle", "materials", "commit"), &AstraAudioServer::set_voxels_bulk, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("add_collider", "root", "material", "recursive"), &AstraAudioServer::add_collider, DEFVAL(true));
	ClassDB::bind_method(D_METHOD("update_geometry_transform", "handle", "transform"), &AstraAudioServer::update_geometry_transform);
	ClassDB::bind_method(D_METHOD("remove_geometry", "handle"), &AstraAudioServer::remove_geometry);

	ClassDB::bind_method(D_METHOD("play_one_shot", "stream", "position", "volume_db", "pitch_scale", "min_distance", "max_distance"),
			&AstraAudioServer::play_one_shot,
			DEFVAL(0.0f),
			DEFVAL(1.0f),
			DEFVAL(1.0f),
			DEFVAL(60.0f));
	ClassDB::bind_method(D_METHOD("play_one_shot_pcm", "pcm16_bytes", "channels", "sample_rate", "position", "volume_db", "pitch_scale", "min_distance", "max_distance"),
			&AstraAudioServer::play_one_shot_pcm,
			DEFVAL(0.0f),
			DEFVAL(1.0f),
			DEFVAL(1.0f),
			DEFVAL(60.0f));

	ClassDB::bind_method(D_METHOD("create_voice", "position", "loop", "volume_db", "pitch_scale", "min_distance", "max_distance"),
			&AstraAudioServer::create_voice,
			DEFVAL(false),
			DEFVAL(0.0f),
			DEFVAL(1.0f),
			DEFVAL(1.0f),
			DEFVAL(60.0f));
	ClassDB::bind_method(D_METHOD("set_voice_stream", "voice_handle", "stream", "loop"), &AstraAudioServer::set_voice_stream, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("update_voice", "voice_handle", "position", "volume_db", "pitch_scale", "max_distance"),
			&AstraAudioServer::update_voice,
			DEFVAL(0.0f),
			DEFVAL(1.0f),
			DEFVAL(60.0f));
	ClassDB::bind_method(D_METHOD("play_voice", "voice_handle"), &AstraAudioServer::play_voice);
	ClassDB::bind_method(D_METHOD("stop_voice", "voice_handle"), &AstraAudioServer::stop_voice);
	ClassDB::bind_method(D_METHOD("is_voice_playing", "voice_handle"), &AstraAudioServer::is_voice_playing);
	ClassDB::bind_method(D_METHOD("destroy_voice", "voice_handle"), &AstraAudioServer::destroy_voice);
	ClassDB::bind_method(D_METHOD("prewarm_stream", "stream"), &AstraAudioServer::prewarm_stream);
	ClassDB::bind_method(D_METHOD("is_stream_ready", "stream"), &AstraAudioServer::is_stream_ready);
	ClassDB::bind_method(D_METHOD("get_pending_decode_count"), &AstraAudioServer::get_pending_decode_count);

	ClassDB::bind_method(D_METHOD("query_muffling", "source_position", "wait_for_raytrace"), &AstraAudioServer::query_muffling, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("get_stats"), &AstraAudioServer::get_stats);
}
