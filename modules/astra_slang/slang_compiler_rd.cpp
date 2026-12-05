#include "slang_compiler_rd.h"

#include "core/crypto/hashing_context.h"
#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "core/variant/array.h"

#ifdef ASTRA_SLANG_ENABLED
#include <slang-com-ptr.h>
#include <slang.h>
#include <atomic>
#include <cstring>
#include <vector>
#endif

SlangCompilerRD *SlangCompilerRD::singleton = nullptr;

#ifdef ASTRA_SLANG_ENABLED

namespace {

class GodotSlangBlob : public ISlangBlob {
	std::atomic<uint32_t> ref_count{ 1 };
	PackedByteArray data;

public:
	explicit GodotSlangBlob(const PackedByteArray &p_data) :
			data(p_data) {}

	SLANG_NO_THROW SlangResult SLANG_MCALL queryInterface(SlangUUID const &uuid, void **outObject) override {
		if (uuid == ISlangUnknown::getTypeGuid() || uuid == ISlangBlob::getTypeGuid()) {
			addRef();
			*outObject = static_cast<ISlangBlob *>(this);
			return SLANG_OK;
		}
		return SLANG_E_NO_INTERFACE;
	}

	SLANG_NO_THROW uint32_t SLANG_MCALL addRef() override {
		return ++ref_count;
	}

	SLANG_NO_THROW uint32_t SLANG_MCALL release() override {
		uint32_t c = --ref_count;
		if (c == 0) {
			memdelete(this);
		}
		return c;
	}

	SLANG_NO_THROW void const *SLANG_MCALL getBufferPointer() override {
		return data.ptr();
	}

	SLANG_NO_THROW size_t SLANG_MCALL getBufferSize() override {
		return size_t(data.size());
	}
};

class GodotSlangFileSystem : public ISlangFileSystem {
	std::atomic<uint32_t> ref_count{ 1 };

public:
	SLANG_NO_THROW SlangResult SLANG_MCALL queryInterface(SlangUUID const &uuid, void **outObject) override {
		if (uuid == ISlangUnknown::getTypeGuid() || uuid == ISlangCastable::getTypeGuid() || uuid == ISlangFileSystem::getTypeGuid()) {
			addRef();
			*outObject = static_cast<ISlangFileSystem *>(this);
			return SLANG_OK;
		}
		return SLANG_E_NO_INTERFACE;
	}

	SLANG_NO_THROW uint32_t SLANG_MCALL addRef() override { return ++ref_count; }
	SLANG_NO_THROW uint32_t SLANG_MCALL release() override {
		uint32_t c = --ref_count;
		if (c == 0) {
			memdelete(this);
		}
		return c;
	}

	SLANG_NO_THROW void *SLANG_MCALL castAs(const SlangUUID &guid) override {
		if (guid == ISlangFileSystem::getTypeGuid() || guid == ISlangCastable::getTypeGuid()) {
			return static_cast<ISlangFileSystem *>(this);
		}
		return nullptr;
	}

	SLANG_NO_THROW SlangResult SLANG_MCALL loadFile(char const *path, ISlangBlob **outBlob) override {
		if (!path || !outBlob) {
			return SLANG_E_INVALID_ARG;
		}
		String spath = String::utf8(path);
		if (!FileAccess::exists(spath) && !spath.begins_with("res://") && !spath.begins_with("user://")) {
			String res_candidate = "res://" + spath;
			if (FileAccess::exists(res_candidate)) {
				spath = res_candidate;
			}
		}
		Error err = OK;
		PackedByteArray bytes = FileAccess::get_file_as_bytes(spath, &err);
		if (err != OK || bytes.is_empty()) {
			return SLANG_E_NOT_FOUND;
		}
		GodotSlangBlob *blob = memnew(GodotSlangBlob(bytes));
		*outBlob = blob;
		return SLANG_OK;
	}
};

static RD::ShaderStage _map_slang_stage(SlangStage p_stage) {
	switch (p_stage) {
		case SLANG_STAGE_VERTEX:
			return RD::SHADER_STAGE_VERTEX;
		case SLANG_STAGE_FRAGMENT:
			return RD::SHADER_STAGE_FRAGMENT;
		case SLANG_STAGE_COMPUTE:
			return RD::SHADER_STAGE_COMPUTE;
		case SLANG_STAGE_HULL:
			return RD::SHADER_STAGE_TESSELATION_CONTROL;
		case SLANG_STAGE_DOMAIN:
			return RD::SHADER_STAGE_TESSELATION_EVALUATION;
		default:
			return RD::SHADER_STAGE_MAX;
	}
}

static String _stage_name(SlangStage p_stage) {
	switch (p_stage) {
		case SLANG_STAGE_VERTEX:
			return "vertex";
		case SLANG_STAGE_FRAGMENT:
			return "fragment";
		case SLANG_STAGE_COMPUTE:
			return "compute";
		case SLANG_STAGE_HULL:
			return "tesselation_control";
		case SLANG_STAGE_DOMAIN:
			return "tesselation_evaluation";
		default:
			return "unknown";
	}
}

} // namespace

#endif // ASTRA_SLANG_ENABLED

SlangCompilerRD::SlangCompilerRD() {
	singleton = this;
#ifdef ASTRA_SLANG_ENABLED
	slang::IGlobalSession *gs = nullptr;
	if (SLANG_SUCCEEDED(slang::createGlobalSession(&gs)) && gs) {
		global_session_ptr = gs;
		initialized = true;
	}
#endif
}

SlangCompilerRD::~SlangCompilerRD() {
#ifdef ASTRA_SLANG_ENABLED
	if (global_session_ptr) {
		static_cast<slang::IGlobalSession *>(global_session_ptr)->release();
		global_session_ptr = nullptr;
	}
#endif
	if (singleton == this) {
		singleton = nullptr;
	}
}

bool SlangCompilerRD::is_slang_available() const {
#ifdef ASTRA_SLANG_ENABLED
	return initialized && global_session_ptr != nullptr;
#else
	return false;
#endif
}

String SlangCompilerRD::get_slang_version() const {
#ifdef ASTRA_SLANG_ENABLED
	if (global_session_ptr) {
		const char *tag = static_cast<slang::IGlobalSession *>(global_session_ptr)->getBuildTagString();
		return tag ? String::utf8(tag) : String("slang");
	}
	return "slang";
#else
	return "disabled";
#endif
}

void SlangCompilerRD::clear_cache() {
	program_cache.clear();
}

uint64_t SlangCompilerRD::_hash_compile_key(const String &p_source, const Dictionary &p_spec_constants) {
	uint64_t h = p_source.hash64();
	Array keys = p_spec_constants.keys();
	keys.sort();
	for (int i = 0; i < keys.size(); ++i) {
		const Variant &k = keys[i];
		h = hash_djb2_one_64(String(k).hash64(), h);
		h = hash_djb2_one_64(String(p_spec_constants[k]).hash64(), h);
	}
	return h;
}

bool SlangCompilerRD::compile_source_to_spirv(
		const String &p_source,
		const String &p_virtual_path,
		const Dictionary &p_spec_constants,
		Ref<RDShaderSPIRV> &r_spirv,
		Dictionary &r_reflection,
		String &r_error) {
	const uint64_t cache_key = _hash_compile_key(p_source, p_spec_constants);
	if (HashMap<uint64_t, CachedProgram>::Iterator it = program_cache.find(cache_key)) {
		r_spirv = it->value.spirv;
		r_reflection = it->value.reflection.duplicate(true);
		return true;
	}

#ifndef ASTRA_SLANG_ENABLED
	r_error = "Slang compiler SDK not enabled in this build (ASTRA_SLANG_ENABLED is not set).";
	return false;
#else
	if (!is_slang_available()) {
		r_error = "Slang global session failed to initialize.";
		return false;
	}

	slang::IGlobalSession *gs = static_cast<slang::IGlobalSession *>(global_session_ptr);

	slang::TargetDesc target_desc = {};
	target_desc.format = SLANG_SPIRV;
	target_desc.profile = gs->findProfile("spirv_1_5");
	target_desc.flags = SLANG_TARGET_FLAG_GENERATE_SPIRV_DIRECTLY;

	Slang::ComPtr<GodotSlangFileSystem> vfs;
	vfs.attach(memnew(GodotSlangFileSystem));

	slang::SessionDesc session_desc = {};
	session_desc.targets = &target_desc;
	session_desc.targetCount = 1;
	session_desc.fileSystem = vfs.get();

	Slang::ComPtr<slang::ISession> session;
	if (SLANG_FAILED(gs->createSession(session_desc, session.writeRef()))) {
		r_error = "Failed to create Slang compilation session.";
		return false;
	}

	const CharString src_utf8 = p_source.utf8();
	const CharString path_utf8 = p_virtual_path.utf8();
	Slang::ComPtr<slang::IBlob> diag_blob;
	slang::IModule *main_module = session->loadModuleFromSourceString(
			"astra_main",
			path_utf8.get_data(),
			src_utf8.get_data(),
			diag_blob.writeRef());

	if (!main_module) {
		r_error = diag_blob ? String::utf8(static_cast<const char *>(diag_blob->getBufferPointer()), int(diag_blob->getBufferSize())) : "Failed to load Slang module.";
		return false;
	}

	const int ep_count = main_module->getDefinedEntryPointCount();
	if (ep_count <= 0) {
		r_error = "No [shader(...)] entry points found in Slang module.";
		return false;
	}

	std::vector<Slang::ComPtr<slang::IComponentType>> components;
	components.push_back(Slang::ComPtr<slang::IComponentType>(main_module));

	std::vector<Slang::ComPtr<slang::IEntryPoint>> entry_points;
	for (int i = 0; i < ep_count; ++i) {
		Slang::ComPtr<slang::IEntryPoint> ep;
		if (SLANG_SUCCEEDED(main_module->getDefinedEntryPoint(i, ep.writeRef())) && ep) {
			entry_points.push_back(ep);
			components.push_back(Slang::ComPtr<slang::IComponentType>(ep.get()));
		}
	}

	// Optional link-time specialization constants module.
	if (!p_spec_constants.is_empty()) {
		String spec_src;
		Array keys = p_spec_constants.keys();
		for (int i = 0; i < keys.size(); ++i) {
			const String k = String(keys[i]);
			const Variant &v = p_spec_constants[keys[i]];
			if (v.get_type() == Variant::BOOL) {
				spec_src += vformat("export static const bool %s = %s;\n", k, bool(v) ? "true" : "false");
			} else if (v.get_type() == Variant::INT) {
				spec_src += vformat("export static const uint %s = %du;\n", k, uint32_t(int64_t(v)));
			} else if (v.get_type() == Variant::FLOAT) {
				spec_src += vformat("export static const float %s = %f;\n", k, float(v));
			}
		}
		if (!spec_src.is_empty()) {
			const CharString spec_utf8 = spec_src.utf8();
			Slang::ComPtr<slang::IBlob> spec_diag;
			slang::IModule *spec_mod = session->loadModuleFromSourceString(
					"astra_spec",
					"astra_spec.slang",
					spec_utf8.get_data(),
					spec_diag.writeRef());
			if (spec_mod) {
				components.push_back(Slang::ComPtr<slang::IComponentType>(spec_mod));
			}
		}
	}

	LocalVector<slang::IComponentType *> raw_components;
	raw_components.resize(uint32_t(components.size()));
	for (uint32_t i = 0; i < uint32_t(components.size()); ++i) {
		raw_components[i] = components[i].get();
	}

	Slang::ComPtr<slang::IComponentType> composed;
	Slang::ComPtr<slang::IBlob> compose_diag;
	if (SLANG_FAILED(session->createCompositeComponentType(
				raw_components.ptr(),
				SlangInt(raw_components.size()),
				composed.writeRef(),
				compose_diag.writeRef()))) {
		r_error = compose_diag ? String::utf8(static_cast<const char *>(compose_diag->getBufferPointer()), int(compose_diag->getBufferSize())) : "Failed to compose Slang program.";
		return false;
	}

	Slang::ComPtr<slang::IComponentType> linked;
	Slang::ComPtr<slang::IBlob> link_diag;
	if (SLANG_FAILED(composed->link(linked.writeRef(), link_diag.writeRef()))) {
		r_error = link_diag ? String::utf8(static_cast<const char *>(link_diag->getBufferPointer()), int(link_diag->getBufferSize())) : "Failed to link Slang program.";
		return false;
	}

	Ref<RDShaderSPIRV> spirv;
	spirv.instantiate();

	Dictionary refl;
	Array refl_entries;
	Array refl_params;

	slang::ProgramLayout *layout = linked->getLayout();
	if (layout) {
		const unsigned param_count = layout->getParameterCount();
		for (unsigned p = 0; p < param_count; ++p) {
			slang::VariableLayoutReflection *param = layout->getParameterByIndex(p);
			if (!param) {
				continue;
			}
			Dictionary pd;
			pd["name"] = param->getName() ? String::utf8(param->getName()) : String();
			pd["binding_index"] = int(param->getBindingIndex());
			pd["binding_space"] = int(param->getBindingSpace());
			pd["category"] = int(param->getCategory());
			if (param->getTypeLayout()) {
				pd["size_bytes"] = int64_t(param->getTypeLayout()->getSize());
			}
			refl_params.push_back(pd);
		}
	}

	for (uint32_t i = 0; i < entry_points.size(); ++i) {
		Slang::ComPtr<slang::IBlob> code_blob;
		Slang::ComPtr<slang::IBlob> ep_diag;
		if (SLANG_FAILED(linked->getEntryPointCode(SlangInt(i), 0, code_blob.writeRef(), ep_diag.writeRef())) || !code_blob) {
			r_error = ep_diag ? String::utf8(static_cast<const char *>(ep_diag->getBufferPointer()), int(ep_diag->getBufferSize())) : "Failed to emit SPIR-V for entry point.";
			return false;
		}

		SlangStage stage = SLANG_STAGE_NONE;
		String ep_name;
		if (layout && i < unsigned(layout->getEntryPointCount())) {
			slang::EntryPointReflection *ep_refl = layout->getEntryPointByIndex(i);
			if (ep_refl) {
				stage = ep_refl->getStage();
				if (ep_refl->getName()) {
					ep_name = String::utf8(ep_refl->getName());
				}
			}
		}

		RD::ShaderStage rd_stage = _map_slang_stage(stage);
		if (rd_stage != RD::SHADER_STAGE_MAX) {
			PackedByteArray bytes;
			bytes.resize(int64_t(code_blob->getBufferSize()));
			std::memcpy(bytes.ptrw(), code_blob->getBufferPointer(), code_blob->getBufferSize());
			spirv->set_stage_bytecode(rd_stage, bytes);

			Dictionary ed;
			ed["name"] = ep_name;
			ed["stage"] = _stage_name(stage);
			ed["spirv_bytes"] = int64_t(bytes.size());
			refl_entries.push_back(ed);
		}
	}

	refl["slang_version"] = get_slang_version();
	refl["entry_points"] = refl_entries;
	refl["parameters"] = refl_params;
	refl["spec_constants"] = p_spec_constants.duplicate(true);

	CachedProgram cached;
	cached.spirv = spirv;
	cached.reflection = refl;
	program_cache[cache_key] = cached;

	r_spirv = spirv;
	r_reflection = refl.duplicate(true);
	r_error = String();
	return true;
#endif
}

bool SlangCompilerRD::compile_file_to_spirv(
		const String &p_res_path,
		const Dictionary &p_spec_constants,
		Ref<RDShaderSPIRV> &r_spirv,
		Dictionary &r_reflection,
		String &r_error) {
	Error err = OK;
	String src = FileAccess::get_file_as_string(p_res_path, &err);
	if (err != OK || src.is_empty()) {
		r_error = vformat("Failed to read Slang shader file: %s", p_res_path);
		return false;
	}
	return compile_source_to_spirv(src, p_res_path, p_spec_constants, r_spirv, r_reflection, r_error);
}

Dictionary SlangCompilerRD::compile_source_dict(const String &p_source, const String &p_virtual_path, const Dictionary &p_spec_constants) {
	Ref<RDShaderSPIRV> spirv;
	Dictionary refl;
	String err;
	bool ok = compile_source_to_spirv(p_source, p_virtual_path, p_spec_constants, spirv, refl, err);
	Dictionary out;
	out["ok"] = ok;
	out["error"] = err;
	out["reflection"] = refl;
	out["spirv"] = spirv;
	return out;
}

void SlangCompilerRD::_bind_methods() {
	ClassDB::bind_method(D_METHOD("is_slang_available"), &SlangCompilerRD::is_slang_available);
	ClassDB::bind_method(D_METHOD("get_slang_version"), &SlangCompilerRD::get_slang_version);
	ClassDB::bind_method(D_METHOD("clear_cache"), &SlangCompilerRD::clear_cache);
	ClassDB::bind_method(D_METHOD("get_cache_size"), &SlangCompilerRD::get_cache_size);
	ClassDB::bind_method(D_METHOD("compile_source_dict", "source", "virtual_path", "spec_constants"),
			&SlangCompilerRD::compile_source_dict, DEFVAL("inline.slang"), DEFVAL(Dictionary()));
}
