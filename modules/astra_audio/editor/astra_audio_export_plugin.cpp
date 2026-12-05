#include "astra_audio_export_plugin.h"

#include "core/io/file_access.h"
#include "core/version.h"
#include "editor/export/editor_export_platform.h"
#include "editor/file_system/editor_paths.h"

void AstraAudioExportPlugin::_export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) {
	if (!p_features.has("windows")) {
		return;
	}

	String template_dir;
	const Ref<EditorExportPreset> preset = get_export_preset();
	if (preset.is_valid()) {
		const String custom = preset->get(p_debug ? "custom_template/debug" : "custom_template/release");
		if (!custom.is_empty()) {
			template_dir = custom.get_base_dir();
		}
	}
	if (template_dir.is_empty()) {
		template_dir = EditorPaths::get_singleton()->get_export_templates_dir().path_join(GODOT_VERSION_FULL_CONFIG);
	}

	const char *libs[] = { "vaudionative.dll", "soft_oal.dll" };
	for (const char *lib : libs) {
		String candidate = template_dir.path_join(lib);
		if (FileAccess::exists(candidate)) {
			add_shared_object(candidate, Vector<String>(), String());
		}
	}
}
