/**************************************************************************/
/*  upscaler_installer.cpp                                                */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "upscaler_installer.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/file_dialog.h"
#include "scene/gui/label.h"
#include "scene/gui/margin_container.h"
#include "scene/gui/rich_text_label.h"

static const char *XESS_DLL = "libxess.dll";
static const char *FSR_LOADER_DLL = "amd_fidelityfx_loader_vk.dll";
static const char *FSR_RUNTIME_DLLS[] = {
	"amd_fidelityfx_loader_vk.dll",
	"amd_fidelityfx_upscaler_vk.dll",
	"amd_fidelityfx_framegeneration_vk.dll",
};

String UpscalerInstaller::_get_install_dir() const {
	return OS::get_singleton()->get_executable_path().get_base_dir();
}

void UpscalerInstaller::_update_status() {
	const String dir = _get_install_dir();
	if (xess_status) {
		const bool installed = FileAccess::exists(dir.path_join(XESS_DLL));
		xess_status->set_text(installed ? TTR("Intel XeSS: installed") : TTR("Intel XeSS: not installed"));
	}
	if (fsr_status) {
		const bool installed = FileAccess::exists(dir.path_join(FSR_LOADER_DLL));
		fsr_status->set_text(installed ? TTR("AMD FSR: installed") : TTR("AMD FSR: not installed"));
	}
}

void UpscalerInstaller::_log_line(const String &p_text) {
	if (log) {
		log->add_text(p_text + "\n");
	}
}

void UpscalerInstaller::_copy_file(const String &p_from) {
	const String to = _get_install_dir().path_join(p_from.get_file());
	const Error err = DirAccess::copy_absolute(p_from, to);
	if (err == OK) {
		_log_line(vformat(TTR("Copied %s."), p_from.get_file()));
	} else {
		_log_line(vformat(TTR("Failed to copy %s (error %d)."), p_from.get_file(), (int)err));
	}
}

void UpscalerInstaller::_copy_selected_file(const String &p_path) {
	if (pending_kind == KIND_XESS) {
		if (p_path.get_file().to_lower() != XESS_DLL) {
			_log_line(vformat(TTR("%s is not %s; choose the XeSS runtime DLL."), p_path.get_file(), XESS_DLL));
			return;
		}
		_copy_file(p_path);
	} else {
		// A single FidelityFX DLL was picked: copy it and its siblings that
		// exist next to it.
		const String dir = p_path.get_base_dir();
		for (const char *dll : FSR_RUNTIME_DLLS) {
			const String candidate = dir.path_join(dll);
			if (FileAccess::exists(candidate)) {
				_copy_file(candidate);
			}
		}
	}
	_update_status();
}

void UpscalerInstaller::_copy_fsr_dir(const String &p_dir) {
	for (const char *dll : FSR_RUNTIME_DLLS) {
		const String candidate = p_dir.path_join(dll);
		if (FileAccess::exists(candidate)) {
			_copy_file(candidate);
		} else {
			_log_line(vformat(TTR("%s not found in the chosen folder."), dll));
		}
	}
	_update_status();
}

void UpscalerInstaller::_choose(Kind p_kind) {
	pending_kind = p_kind;
	if (p_kind == KIND_XESS) {
		file_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_FILE);
		file_dialog->set_title(TTR("Select libxess.dll"));
	} else {
		file_dialog->set_file_mode(FileDialog::FILE_MODE_OPEN_DIR);
		file_dialog->set_title(TTR("Select the folder with the FidelityFX Vulkan DLLs"));
	}
	file_dialog->popup_centered(Vector2i(720, 480) * EDSCALE);
}

void UpscalerInstaller::_open_folder() {
	OS::get_singleton()->shell_show_in_file_manager(_get_install_dir(), true);
}

void UpscalerInstaller::popup_installer() {
	_update_status();
	if (log) {
		log->clear();
	}
	popup_centered_clamped(Size2(760, 520) * EDSCALE, 0.9);
}

UpscalerInstaller::UpscalerInstaller() {
	set_title(TTR("XeSS / FSR Runtime Setup"));
	get_ok_button()->set_text(TTR("Close"));

	MarginContainer *margin = memnew(MarginContainer);
	margin->add_theme_constant_override("margin_left", 12);
	margin->add_theme_constant_override("margin_right", 12);
	margin->add_theme_constant_override("margin_top", 8);
	margin->add_theme_constant_override("margin_bottom", 8);
	add_child(margin);

	VBoxContainer *vb = memnew(VBoxContainer);
	vb->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	margin->add_child(vb);

	RichTextLabel *intro = memnew(RichTextLabel);
	intro->set_fit_content(true);
	intro->set_use_bbcode(true);
	intro->set_text(TTR("XeSS and FSR are provided by Intel and AMD as separate runtime DLLs. They are not bundled with this editor. Point at the SDKs you have installed and the DLLs are copied next to the editor executable:\n") + _get_install_dir());
	vb->add_child(intro);

	HBoxContainer *xess_row = memnew(HBoxContainer);
	vb->add_child(xess_row);
	xess_status = memnew(Label);
	xess_status->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	xess_row->add_child(xess_status);
	Button *xess_button = memnew(Button);
	xess_button->set_text(TTR("Select libxess.dll..."));
	xess_button->connect(SceneStringName(pressed), callable_mp(this, &UpscalerInstaller::_choose_xess));
	xess_row->add_child(xess_button);

	HBoxContainer *fsr_row = memnew(HBoxContainer);
	vb->add_child(fsr_row);
	fsr_status = memnew(Label);
	fsr_status->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	fsr_row->add_child(fsr_status);
	Button *fsr_button = memnew(Button);
	fsr_button->set_text(TTR("Select FidelityFX folder..."));
	fsr_button->connect(SceneStringName(pressed), callable_mp(this, &UpscalerInstaller::_choose_fsr));
	fsr_row->add_child(fsr_button);

	HBoxContainer *actions = memnew(HBoxContainer);
	vb->add_child(actions);
	Button *open_button = memnew(Button);
	open_button->set_text(TTR("Open editor folder"));
	open_button->connect(SceneStringName(pressed), callable_mp(this, &UpscalerInstaller::_open_folder));
	actions->add_child(open_button);

	Label *restart_note = memnew(Label);
	restart_note->set_text(TTR("Restart the editor after installing for the runtimes to be picked up."));
	restart_note->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	vb->add_child(restart_note);

	log = memnew(RichTextLabel);
	log->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	log->set_scroll_follow(true);
	vb->add_child(log);

	file_dialog = memnew(FileDialog);
	file_dialog->set_access(FileDialog::ACCESS_FILESYSTEM);
	file_dialog->add_filter("*.dll", TTR("Runtime DLLs"));
	file_dialog->connect(SNAME("file_selected"), callable_mp(this, &UpscalerInstaller::_copy_selected_file));
	file_dialog->connect(SNAME("dir_selected"), callable_mp(this, &UpscalerInstaller::_copy_fsr_dir));
	add_child(file_dialog);

	_update_status();
}
