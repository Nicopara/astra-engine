#include "resource_importer_slang.h"

#include "../slang_shader.h"

#include "core/io/file_access.h"
#include "core/io/resource_saver.h"

void ResourceImporterSlang::get_import_options(const String &p_path, List<ImportOption> *r_options, int p_preset) const {
	r_options->push_back(ImportOption(PropertyInfo(Variant::INT, "quality_tier", PROPERTY_HINT_ENUM, "Low,Medium,High,Epic"), 2));
}

Error ResourceImporterSlang::import(
		ResourceUID::ID p_source_id,
		const String &p_source_file,
		const String &p_save_path,
		const HashMap<StringName, Variant> &p_options,
		List<String> *r_platform_variants,
		List<String> *r_gen_files,
		Variant *r_metadata) {
	Error err = OK;
	String src = FileAccess::get_file_as_string(p_source_file, &err);
	if (err != OK) {
		return err;
	}

	Ref<SlangShader> shader;
	shader.instantiate();
	shader->set_source_path(p_source_file);
	shader->set_source_code(src);

	Dictionary spec;
	if (p_options.has("quality_tier")) {
		spec["ASTRA_QUALITY_TIER"] = int(p_options["quality_tier"]);
	}
	shader->set_spec_constants(spec);

	if (!shader->compile()) {
		ERR_PRINT(vformat("Slang import compile error in %s: %s", p_source_file, shader->get_last_error()));
	}

	return ResourceSaver::save(shader, p_save_path + "." + get_save_extension());
}
