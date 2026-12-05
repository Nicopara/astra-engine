#pragma once

#include "core/io/resource.h"
#include "core/variant/dictionary.h"
#include "servers/rendering/rendering_device_binds.h"

class SlangShader : public Resource {
	GDCLASS(SlangShader, Resource);

private:
	String source_code;
	String source_path = "inline.slang";
	Dictionary spec_constants;
	Ref<RDShaderSPIRV> spirv;
	Dictionary reflection;
	String last_error;

protected:
	static void _bind_methods();

public:
	void set_source_code(const String &p_code);
	String get_source_code() const { return source_code; }

	void set_source_path(const String &p_path);
	String get_source_path() const { return source_path; }

	void set_spec_constants(const Dictionary &p_spec);
	Dictionary get_spec_constants() const { return spec_constants; }

	void set_spirv(const Ref<RDShaderSPIRV> &p_spirv) { spirv = p_spirv; }
	Ref<RDShaderSPIRV> get_spirv() const { return spirv; }

	void set_reflection(const Dictionary &p_refl) { reflection = p_refl; }
	Dictionary get_reflection() const { return reflection; }

	String get_last_error() const { return last_error; }

	bool compile();
};
