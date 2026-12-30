#include "vaudio_loader.h"

#ifdef ASTRA_AUDIO_VERCIDIUM

#include "core/os/os.h"
#include "core/string/ustring.h"

#ifdef WINDOWS_ENABLED
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace {

void *open_shared_lib(const char *p_name) {
#ifdef WINDOWS_ENABLED
	HMODULE handle = LoadLibraryA(p_name);
	if (handle) {
		return (void *)handle;
	}
	String exe_dir = OS::get_singleton()->get_executable_path().get_base_dir();
	if (!exe_dir.is_empty()) {
		String full = exe_dir.path_join(String::utf8(p_name));
		handle = LoadLibraryW((LPCWSTR)full.utf16().get_data());
		if (handle) {
			return (void *)handle;
		}
	}
	return nullptr;
#else
	void *handle = dlopen(p_name, RTLD_NOW | RTLD_LOCAL);
	if (handle) {
		return handle;
	}
	String exe_dir = OS::get_singleton()->get_executable_path().get_base_dir();
	if (!exe_dir.is_empty()) {
		String full = exe_dir.path_join(String::utf8(p_name));
		handle = dlopen(full.utf8().get_data(), RTLD_NOW | RTLD_LOCAL);
	}
	return handle;
#endif
}

void close_shared_lib(void *p_handle) {
	if (!p_handle) {
		return;
	}
#ifdef WINDOWS_ENABLED
	FreeLibrary((HMODULE)p_handle);
#else
	dlclose(p_handle);
#endif
}

template <typename T>
bool load_sym(void *p_handle, const char *p_name, T &r_fn) {
#ifdef WINDOWS_ENABLED
	FARPROC proc = GetProcAddress((HMODULE)p_handle, p_name);
#else
	void *proc = dlsym(p_handle, p_name);
#endif
	r_fn = reinterpret_cast<T>(proc);
	return r_fn != nullptr;
}

} // namespace

bool VaudioAPI::load() {
	if (loaded) {
		return true;
	}

#ifdef WINDOWS_ENABLED
	const char *lib_name = "vaudionative.dll";
#elif defined(MACOS_ENABLED)
	const char *lib_name = "libvaudionative.dylib";
#else
	const char *lib_name = "libvaudionative.so";
#endif

	module_handle = open_shared_lib(lib_name);
	if (!module_handle) {
		return false;
	}

	bool ok = true;
	ok &= load_sym(module_handle, "vaWorldCreate", WorldCreate);
	ok &= load_sym(module_handle, "vaWorldDestroy", WorldDestroy);
	ok &= load_sym(module_handle, "vaWorldUpdate", WorldUpdate);
	ok &= load_sym(module_handle, "vaWorldWait", WorldWait);
	ok &= load_sym(module_handle, "vaWorldSetPosition", WorldSetPosition);
	ok &= load_sym(module_handle, "vaWorldSetSize", WorldSetSize);
	ok &= load_sym(module_handle, "vaWorldSetEpsilon", WorldSetEpsilon);
	ok &= load_sym(module_handle, "vaWorldSetMetersPerUnit", WorldSetMetersPerUnit);
	ok &= load_sym(module_handle, "vaWorldSetInverseSpeedOfSound", WorldSetInverseSpeedOfSound);
	ok &= load_sym(module_handle, "vaWorldSetMaximumGroupedEAXCount", WorldSetMaximumGroupedEAXCount);
	ok &= load_sym(module_handle, "vaWorldSetMaximumConcurrencyLevel", WorldSetMaximumConcurrencyLevel);
	ok &= load_sym(module_handle, "vaWorldSetRenderingEnabled", WorldSetRenderingEnabled);
	ok &= load_sym(module_handle, "vaWorldSetCoordinateSystem", WorldSetCoordinateSystem);
	ok &= load_sym(module_handle, "vaWorldSetName", WorldSetName);
	ok &= load_sym(module_handle, "vaWorldAddPrimitive_", WorldAddPrimitive);
	ok &= load_sym(module_handle, "vaWorldRemovePrimitive_", WorldRemovePrimitive);
	ok &= load_sym(module_handle, "vaWorldAddEmitter", WorldAddEmitter);
	ok &= load_sym(module_handle, "vaWorldRemoveEmitter", WorldRemoveEmitter);
	ok &= load_sym(module_handle, "vaWorldSetOnReverbUpdatedCallback", WorldSetOnReverbUpdatedCallback);
	ok &= load_sym(module_handle, "vaWorldSetUserData", WorldSetUserData);
	ok &= load_sym(module_handle, "vaWorldGetUserData", WorldGetUserData);
	ok &= load_sym(module_handle, "vaWorldGetRaytracingTime", WorldGetRaytracingTime);

	ok &= load_sym(module_handle, "vaEmitterCreate", EmitterCreate);
	ok &= load_sym(module_handle, "vaEmitterDestroy", EmitterDestroy);
	ok &= load_sym(module_handle, "vaEmitterSetName", EmitterSetName);
	ok &= load_sym(module_handle, "vaEmitterSetPosition", EmitterSetPosition);
	ok &= load_sym(module_handle, "vaEmitterSetAffectsGroupedEAX", EmitterSetAffectsGroupedEAX);
	ok &= load_sym(module_handle, "vaEmitterSetHasRelativeReverb", EmitterSetHasRelativeReverb);
	ok &= load_sym(module_handle, "vaEmitterSetReverbRayCount", EmitterSetReverbRayCount);
	ok &= load_sym(module_handle, "vaEmitterSetReverbBounceCount", EmitterSetReverbBounceCount);
	ok &= load_sym(module_handle, "vaEmitterSetOcclusionRayCount", EmitterSetOcclusionRayCount);
	ok &= load_sym(module_handle, "vaEmitterSetOcclusionBounceCount", EmitterSetOcclusionBounceCount);
	ok &= load_sym(module_handle, "vaEmitterSetPermeationRayCount", EmitterSetPermeationRayCount);
	ok &= load_sym(module_handle, "vaEmitterSetPermeationBounceCount", EmitterSetPermeationBounceCount);
	ok &= load_sym(module_handle, "vaEmitterAddTarget", EmitterAddTarget);
	ok &= load_sym(module_handle, "vaEmitterRemoveTarget", EmitterRemoveTarget);
	ok &= load_sym(module_handle, "vaEmitterHasRaytracedTarget", EmitterHasRaytracedTarget);
	ok &= load_sym(module_handle, "vaEmitterGetTargetFilter", EmitterGetTargetFilter);
	ok &= load_sym(module_handle, "vaEmitterGetEAX", EmitterGetEAX);
	ok &= load_sym(module_handle, "vaEmitterSetOnRaytracingCompleteCallback", EmitterSetOnRaytracingCompleteCallback);
	ok &= load_sym(module_handle, "vaEmitterSetUserData", EmitterSetUserData);
	ok &= load_sym(module_handle, "vaEmitterGetUserData", EmitterGetUserData);

	ok &= load_sym(module_handle, "vaPrismPrimitiveCreate", PrismPrimitiveCreate);
	ok &= load_sym(module_handle, "vaPrismPrimitiveDestroy", PrismPrimitiveDestroy);
	ok &= load_sym(module_handle, "vaPrismPrimitiveSetMaterial", PrismPrimitiveSetMaterial);
	ok &= load_sym(module_handle, "vaPrismPrimitiveSetSize", PrismPrimitiveSetSize);
	ok &= load_sym(module_handle, "vaPrismPrimitiveSetTransform", PrismPrimitiveSetTransform);

	ok &= load_sym(module_handle, "vaSpherePrimitiveCreate", SpherePrimitiveCreate);
	ok &= load_sym(module_handle, "vaSpherePrimitiveDestroy", SpherePrimitiveDestroy);
	ok &= load_sym(module_handle, "vaSpherePrimitiveSetMaterial", SpherePrimitiveSetMaterial);
	ok &= load_sym(module_handle, "vaSpherePrimitiveSetCenter", SpherePrimitiveSetCenter);
	ok &= load_sym(module_handle, "vaSpherePrimitiveSetRadius", SpherePrimitiveSetRadius);

	ok &= load_sym(module_handle, "vaCapsulePrimitiveCreate", CapsulePrimitiveCreate);
	ok &= load_sym(module_handle, "vaCapsulePrimitiveDestroy", CapsulePrimitiveDestroy);
	ok &= load_sym(module_handle, "vaCapsulePrimitiveSetMaterial", CapsulePrimitiveSetMaterial);
	ok &= load_sym(module_handle, "vaCapsulePrimitiveSetRadius", CapsulePrimitiveSetRadius);
	ok &= load_sym(module_handle, "vaCapsulePrimitiveSetLength", CapsulePrimitiveSetLength);
	ok &= load_sym(module_handle, "vaCapsulePrimitiveSetTransform", CapsulePrimitiveSetTransform);

	ok &= load_sym(module_handle, "vaMeshPrimitiveCreate", MeshPrimitiveCreate);
	ok &= load_sym(module_handle, "vaMeshPrimitiveDestroy", MeshPrimitiveDestroy);
	ok &= load_sym(module_handle, "vaMeshPrimitiveSetTransform", MeshPrimitiveSetTransform);

	ok &= load_sym(module_handle, "vaVoxelPrimitiveCreate", VoxelPrimitiveCreate);
	ok &= load_sym(module_handle, "vaVoxelPrimitiveDestroy", VoxelPrimitiveDestroy);
	ok &= load_sym(module_handle, "vaVoxelPrimitiveSetMaterial", VoxelPrimitiveSetMaterial);
	ok &= load_sym(module_handle, "vaVoxelPrimitiveSetScale", VoxelPrimitiveSetScale);
	ok &= load_sym(module_handle, "vaVoxelPrimitiveSetTransform", VoxelPrimitiveSetTransform);
	ok &= load_sym(module_handle, "vaVoxelPrimitiveGetSize", VoxelPrimitiveGetSize);
	ok &= load_sym(module_handle, "vaVoxelPrimitiveSetVoxel", VoxelPrimitiveSetVoxel);
	ok &= load_sym(module_handle, "vaVoxelPrimitiveGetVoxelData", VoxelPrimitiveGetVoxelData);
	ok &= load_sym(module_handle, "vaVoxelPrimitiveSetDataDirty", VoxelPrimitiveSetDataDirty);

	if (!ok) {
		unload();
		return false;
	}

	loaded = true;
	return true;
}

void VaudioAPI::unload() {
	if (module_handle) {
		close_shared_lib(module_handle);
		module_handle = nullptr;
	}
	loaded = false;
}

#endif // ASTRA_AUDIO_VERCIDIUM
