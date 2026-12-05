#pragma once

#include "editor/export/editor_export_plugin.h"

class AstraAudioExportPlugin : public EditorExportPlugin {
	GDCLASS(AstraAudioExportPlugin, EditorExportPlugin);

protected:
	virtual void _export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) override;

public:
	virtual String get_name() const override { return "AstraAudio"; }
};
