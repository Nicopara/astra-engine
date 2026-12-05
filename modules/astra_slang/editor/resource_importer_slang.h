#pragma once

#include "core/io/resource_importer.h"

class ResourceImporterSlang : public ResourceImporter {
	GDCLASS(ResourceImporterSlang, ResourceImporter);

public:
	String get_importer_name() const override { return "astra_slang"; }
	String get_visible_name() const override { return "Slang Shader"; }
	void get_recognized_extensions(List<String> *p_extensions) const override { p_extensions->push_back("slang"); }
	String get_save_extension() const override { return "res"; }
	String get_resource_type() const override { return "SlangShader"; }
	int get_preset_count() const override { return 1; }
	String get_preset_name(int p_preset) const override { return "Default (SPIR-V 1.5)"; }

	void get_import_options(const String &p_path, List<ImportOption> *r_options, int p_preset = 0) const override;
	bool get_option_visibility(const String &p_path, const String &p_option, const HashMap<StringName, Variant> &p_options) const override { return true; }

	Error import(ResourceUID::ID p_source_id, const String &p_source_file, const String &p_save_path, const HashMap<StringName, Variant> &p_options, List<String> *r_platform_variants, List<String> *r_gen_files = nullptr, Variant *r_metadata = nullptr) override;
};
