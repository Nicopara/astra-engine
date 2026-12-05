#include "slang_material.h"

#include "core/object/class_db.h"

void SlangMaterial::set_shader(const Ref<SlangShader> &p_shader) {
	shader = p_shader;
	emit_changed();
}

void SlangMaterial::set_param(const StringName &p_name, const Variant &p_value) {
	parameters[p_name] = p_value;
	emit_changed();
}

Variant SlangMaterial::get_param(const StringName &p_name) const {
	return parameters.get(p_name, Variant());
}

void SlangMaterial::set_parameters(const Dictionary &p_params) {
	parameters = p_params.duplicate(true);
	emit_changed();
}

Array SlangMaterial::get_reflected_parameters() const {
	if (shader.is_null()) {
		return Array();
	}
	Dictionary refl = shader->get_reflection();
	return refl.get("parameters", Array());
}

void SlangMaterial::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_shader", "shader"), &SlangMaterial::set_shader);
	ClassDB::bind_method(D_METHOD("get_shader"), &SlangMaterial::get_shader);
	ClassDB::bind_method(D_METHOD("set_param", "name", "value"), &SlangMaterial::set_param);
	ClassDB::bind_method(D_METHOD("get_param", "name"), &SlangMaterial::get_param);
	ClassDB::bind_method(D_METHOD("set_parameters", "parameters"), &SlangMaterial::set_parameters);
	ClassDB::bind_method(D_METHOD("get_parameters"), &SlangMaterial::get_parameters);
	ClassDB::bind_method(D_METHOD("get_reflected_parameters"), &SlangMaterial::get_reflected_parameters);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "shader", PROPERTY_HINT_RESOURCE_TYPE, "SlangShader"), "set_shader", "get_shader");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "parameters"), "set_parameters", "get_parameters");
}
