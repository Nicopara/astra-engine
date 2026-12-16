#pragma once

#include "astra_vfx_bundle.h"

#include "core/object/ref_counted.h"
#include "core/variant/dictionary.h"

class AstraVfxBaker : public RefCounted {
	GDCLASS(AstraVfxBaker, RefCounted);

protected:
	static void _bind_methods();

public:
	static Dictionary bake_bundle_flipbook(const Ref<AstraVfxBundle> &p_bundle, const String &p_output_path, const Dictionary &p_config = Dictionary());
	static Dictionary bake_bundle_spirv_cache(const Ref<AstraVfxBundle> &p_bundle, const String &p_save_path = String());
	static Dictionary compile_and_run_cpp_sandbox(const String &p_source_dir, const String &p_output_dir, const Dictionary &p_config = Dictionary());
};
