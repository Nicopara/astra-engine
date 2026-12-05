#pragma once

#include "slang_shader.h"

#include "core/io/resource.h"
#include "core/variant/dictionary.h"

class SlangMaterial : public Resource {
	GDCLASS(SlangMaterial, Resource);

private:
	Ref<SlangShader> shader;
	Dictionary parameters;

protected:
	static void _bind_methods();

public:
	void set_shader(const Ref<SlangShader> &p_shader);
	Ref<SlangShader> get_shader() const { return shader; }

	void set_param(const StringName &p_name, const Variant &p_value);
	Variant get_param(const StringName &p_name) const;

	void set_parameters(const Dictionary &p_params);
	Dictionary get_parameters() const { return parameters; }

	Array get_reflected_parameters() const;
};
