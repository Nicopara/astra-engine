#include "slang_shader.h"

#include "slang_compiler_rd.h"

#include "core/object/class_db.h"

void SlangShader::set_source_code(const String &p_code) {
	source_code = p_code;
	emit_changed();
}

void SlangShader::set_source_path(const String &p_path) {
	source_path = p_path;
}

void SlangShader::set_spec_constants(const Dictionary &p_spec) {
	spec_constants = p_spec.duplicate(true);
	emit_changed();
}

bool SlangShader::compile() {
	SlangCompilerRD *compiler = SlangCompilerRD::get_singleton();
	if (!compiler) {
		last_error = "SlangCompilerRD singleton unavailable.";
		return false;
	}
	Ref<RDShaderSPIRV> out_spirv;
	Dictionary out_refl;
	String out_err;
	if (!compiler->compile_source_to_spirv(source_code, source_path, spec_constants, out_spirv, out_refl, out_err)) {
		last_error = out_err;
		return false;
	}
	spirv = out_spirv;
	reflection = out_refl;
	last_error = String();
	emit_changed();
	return true;
}

void SlangShader::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_source_code", "code"), &SlangShader::set_source_code);
	ClassDB::bind_method(D_METHOD("get_source_code"), &SlangShader::get_source_code);
	ClassDB::bind_method(D_METHOD("set_source_path", "path"), &SlangShader::set_source_path);
	ClassDB::bind_method(D_METHOD("get_source_path"), &SlangShader::get_source_path);
	ClassDB::bind_method(D_METHOD("set_spec_constants", "spec_constants"), &SlangShader::set_spec_constants);
	ClassDB::bind_method(D_METHOD("get_spec_constants"), &SlangShader::get_spec_constants);
	ClassDB::bind_method(D_METHOD("set_spirv", "spirv"), &SlangShader::set_spirv);
	ClassDB::bind_method(D_METHOD("get_spirv"), &SlangShader::get_spirv);
	ClassDB::bind_method(D_METHOD("set_reflection", "reflection"), &SlangShader::set_reflection);
	ClassDB::bind_method(D_METHOD("get_reflection"), &SlangShader::get_reflection);
	ClassDB::bind_method(D_METHOD("get_last_error"), &SlangShader::get_last_error);
	ClassDB::bind_method(D_METHOD("compile"), &SlangShader::compile);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "source_code", PROPERTY_HINT_MULTILINE_TEXT), "set_source_code", "get_source_code");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "source_path"), "set_source_path", "get_source_path");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "spec_constants"), "set_spec_constants", "get_spec_constants");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "spirv", PROPERTY_HINT_RESOURCE_TYPE, "RDShaderSPIRV"), "set_spirv", "get_spirv");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "reflection"), "set_reflection", "get_reflection");
}
