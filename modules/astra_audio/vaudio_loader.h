#pragma once

#ifdef ASTRA_AUDIO_VERCIDIUM

#include <vaudio.h>

// Dynamic function table for Vercidium Audio native library (vaudionative.dll / libvaudionative.so).
struct VaudioAPI {
	bool loaded = false;
	void *module_handle = nullptr;

	// World
	VAWorld *(*WorldCreate)(void) = nullptr;
	VAResult (*WorldDestroy)(VAWorld *world) = nullptr;
	VAResult (*WorldUpdate)(VAWorld *world) = nullptr;
	VAResult (*WorldWait)(VAWorld *world) = nullptr;
	VAResult (*WorldSetPosition)(VAWorld *world, VAVector position) = nullptr;
	VAResult (*WorldSetSize)(VAWorld *world, VAVector size) = nullptr;
	VAResult (*WorldSetEpsilon)(VAWorld *world, VAFloat value) = nullptr;
	VAResult (*WorldSetMetersPerUnit)(VAWorld *world, float value) = nullptr;
	VAResult (*WorldSetInverseSpeedOfSound)(VAWorld *world, float value) = nullptr;
	VAResult (*WorldSetMaximumGroupedEAXCount)(VAWorld *world, int value) = nullptr;
	VAResult (*WorldSetMaximumConcurrencyLevel)(VAWorld *world, int value) = nullptr;
	VAResult (*WorldSetRenderingEnabled)(VAWorld *world, bool value) = nullptr;
	VAResult (*WorldSetCoordinateSystem)(VAWorld *world, VACoordinateSystem value) = nullptr;
	VAResult (*WorldSetName)(VAWorld *world, const char *name) = nullptr;
	VAResult (*WorldAddPrimitive)(VAWorld *world, void *primitive) = nullptr;
	VAResult (*WorldRemovePrimitive)(VAWorld *world, void *primitive) = nullptr;
	VAResult (*WorldAddEmitter)(VAWorld *world, VAEmitter *emitter) = nullptr;
	VAResult (*WorldRemoveEmitter)(VAWorld *world, VAEmitter *emitter) = nullptr;
	VAResult (*WorldSetOnReverbUpdatedCallback)(VAWorld *world, void (*callback)(VAWorld *world)) = nullptr;
	VAResult (*WorldSetUserData)(VAWorld *world, void *userData) = nullptr;
	void *(*WorldGetUserData)(const VAWorld *world) = nullptr;
	double (*WorldGetRaytracingTime)(const VAWorld *world) = nullptr;

	// Emitter
	VAEmitter *(*EmitterCreate)(void) = nullptr;
	VAResult (*EmitterDestroy)(VAEmitter *emitter) = nullptr;
	VAResult (*EmitterSetName)(VAEmitter *emitter, const char *name) = nullptr;
	VAResult (*EmitterSetPosition)(VAEmitter *emitter, VAVector position) = nullptr;
	VAResult (*EmitterSetAffectsGroupedEAX)(VAEmitter *emitter, bool value) = nullptr;
	VAResult (*EmitterSetHasRelativeReverb)(VAEmitter *emitter, bool value) = nullptr;
	VAResult (*EmitterSetReverbRayCount)(VAEmitter *emitter, int value) = nullptr;
	VAResult (*EmitterSetReverbBounceCount)(VAEmitter *emitter, int value) = nullptr;
	VAResult (*EmitterSetOcclusionRayCount)(VAEmitter *emitter, int value) = nullptr;
	VAResult (*EmitterSetOcclusionBounceCount)(VAEmitter *emitter, int value) = nullptr;
	VAResult (*EmitterSetPermeationRayCount)(VAEmitter *emitter, int value) = nullptr;
	VAResult (*EmitterSetPermeationBounceCount)(VAEmitter *emitter, int value) = nullptr;
	VAResult (*EmitterAddTarget)(VAEmitter *emitter, VAEmitter *target) = nullptr;
	VAResult (*EmitterRemoveTarget)(VAEmitter *emitter, VAEmitter *target) = nullptr;
	VAResult (*EmitterHasRaytracedTarget)(VAEmitter *emitter, VAEmitter *target) = nullptr;
	VAResult (*EmitterGetTargetFilter)(VAEmitter *emitter, VAEmitter *target, VALowPassFilter **outFilter) = nullptr;
	VAEAXReverb *(*EmitterGetEAX)(const VAEmitter *emitter) = nullptr;
	VAResult (*EmitterSetOnRaytracingCompleteCallback)(VAEmitter *emitter, VAEmitterOnRaytracingComplete callback) = nullptr;
	VAResult (*EmitterSetUserData)(VAEmitter *emitter, void *userData) = nullptr;
	void *(*EmitterGetUserData)(const VAEmitter *emitter) = nullptr;

	// Primitives
	VAPrismPrimitive *(*PrismPrimitiveCreate)(void) = nullptr;
	VAResult (*PrismPrimitiveDestroy)(VAPrismPrimitive *prism) = nullptr;
	VAResult (*PrismPrimitiveSetMaterial)(VAPrismPrimitive *prism, VAMaterialType material) = nullptr;
	VAResult (*PrismPrimitiveSetSize)(VAPrismPrimitive *prism, VAVector size) = nullptr;
	VAResult (*PrismPrimitiveSetTransform)(VAPrismPrimitive *prism, const VAMatrix *transform) = nullptr;

	VASpherePrimitive *(*SpherePrimitiveCreate)(void) = nullptr;
	VAResult (*SpherePrimitiveDestroy)(VASpherePrimitive *sphere) = nullptr;
	VAResult (*SpherePrimitiveSetMaterial)(VASpherePrimitive *sphere, VAMaterialType material) = nullptr;
	VAResult (*SpherePrimitiveSetCenter)(VASpherePrimitive *sphere, VAVector center) = nullptr;
	VAResult (*SpherePrimitiveSetRadius)(VASpherePrimitive *sphere, VAFloat radius) = nullptr;

	VACapsulePrimitive *(*CapsulePrimitiveCreate)(void) = nullptr;
	VAResult (*CapsulePrimitiveDestroy)(VACapsulePrimitive *capsule) = nullptr;
	VAResult (*CapsulePrimitiveSetMaterial)(VACapsulePrimitive *capsule, VAMaterialType material) = nullptr;
	VAResult (*CapsulePrimitiveSetRadius)(VACapsulePrimitive *capsule, VAFloat radius) = nullptr;
	VAResult (*CapsulePrimitiveSetLength)(VACapsulePrimitive *capsule, VAFloat length) = nullptr;
	VAResult (*CapsulePrimitiveSetTransform)(VACapsulePrimitive *capsule, const VAMatrix *transform) = nullptr;

	VAResult (*MeshPrimitiveCreate)(VAMaterialType material, const VAVector *vertices, int vertexCount, VAVector minBounds, VAVector maxBounds, const VAMatrix *transform, VAMeshPrimitive **outPrimitive) = nullptr;
	VAResult (*MeshPrimitiveDestroy)(VAMeshPrimitive *primitive) = nullptr;
	VAResult (*MeshPrimitiveSetTransform)(VAMeshPrimitive *primitive, const VAMatrix *transform) = nullptr;

	VAVoxelPrimitive *(*VoxelPrimitiveCreate)(int width, int height, int depth) = nullptr;
	VAResult (*VoxelPrimitiveDestroy)(VAVoxelPrimitive *voxel) = nullptr;
	VAResult (*VoxelPrimitiveSetMaterial)(VAVoxelPrimitive *voxel, VAMaterialType material) = nullptr;
	VAResult (*VoxelPrimitiveSetScale)(VAVoxelPrimitive *voxel, VAFloat scale) = nullptr;
	VAResult (*VoxelPrimitiveSetTransform)(VAVoxelPrimitive *voxel, const VAMatrix *transform) = nullptr;
	VAResult (*VoxelPrimitiveGetSize)(const VAVoxelPrimitive *voxel, int *width, int *height, int *depth) = nullptr;
	VAResult (*VoxelPrimitiveSetVoxel)(VAVoxelPrimitive *voxel, int x, int y, int z, VAMaterialType material) = nullptr;
	VAMaterialType *(*VoxelPrimitiveGetVoxelData)(VAVoxelPrimitive *voxel) = nullptr;
	VAResult (*VoxelPrimitiveSetDataDirty)(VAVoxelPrimitive *voxel) = nullptr;

	bool load();
	void unload();
};

#else

struct VAWorld;
struct VAEmitter;

// Vercidium Audio is optional and its SDK is not shipped; this placeholder is used when it is disabled.
struct VaudioAPI {
	bool loaded = false;
};

#endif // ASTRA_AUDIO_VERCIDIUM
