#pragma once

#include "core/object/object.h"
#include "core/templates/hash_map.h"
#include "core/variant/dictionary.h"
#include "servers/rendering/rendering_device_binds.h"

class SlangCompilerRD : public Object {
	GDCLASS(SlangCompilerRD, Object);

private:
	static SlangCompilerRD *singleton;

	struct CachedProgram {
		Ref<RDShaderSPIRV> spirv;
		Dictionary reflection;
	};

	HashMap<uint64_t, CachedProgram> program_cache;
	void *global_session_ptr = nullptr;
	bool initialized = false;

	static uint64_t _hash_compile_key(const String &p_source, const Dictionary &p_spec_constants);

protected:
	static void _bind_methods();

public:
	static SlangCompilerRD *get_singleton() { return singleton; }

	SlangCompilerRD();
	~SlangCompilerRD() override;

	bool is_slang_available() const;
	String get_slang_version() const;
	void clear_cache();
	int get_cache_size() const { return int(program_cache.size()); }

	bool compile_source_to_spirv(
			const String &p_source,
			const String &p_virtual_path,
			const Dictionary &p_spec_constants,
			Ref<RDShaderSPIRV> &r_spirv,
			Dictionary &r_reflection,
			String &r_error);

	bool compile_file_to_spirv(
			const String &p_res_path,
			const Dictionary &p_spec_constants,
			Ref<RDShaderSPIRV> &r_spirv,
			Dictionary &r_reflection,
			String &r_error);

	Dictionary compile_source_dict(const String &p_source, const String &p_virtual_path = "inline.slang", const Dictionary &p_spec_constants = Dictionary());
};
