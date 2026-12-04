/**************************************************************************/
/*  upscaler_installer.h                                                  */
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

#pragma once

#include "scene/gui/dialogs.h"

class Button;
class FileDialog;
class Label;
class RichTextLabel;
class VBoxContainer;

// Copies the Intel XeSS and AMD FidelityFX runtime DLLs next to the editor
// executable. The DLLs are not bundled with the editor (they are Intel/AMD
// binaries under their own licenses); the user points at the SDK they have.
class UpscalerInstaller : public AcceptDialog {
	GDCLASS(UpscalerInstaller, AcceptDialog);

	enum Kind {
		KIND_XESS,
		KIND_FSR,
	};

	Kind pending_kind = KIND_XESS;
	FileDialog *file_dialog = nullptr;
	Label *xess_status = nullptr;
	Label *fsr_status = nullptr;
	RichTextLabel *log = nullptr;

	String _get_install_dir() const;
	void _update_status();
	void _choose(Kind p_kind);
	void _choose_xess() { _choose(KIND_XESS); }
	void _choose_fsr() { _choose(KIND_FSR); }
	void _copy_selected_file(const String &p_path);
	void _copy_fsr_dir(const String &p_dir);
	void _copy_file(const String &p_from);
	void _log_line(const String &p_text);
	void _open_folder();

protected:
	static void _bind_methods() {}

public:
	UpscalerInstaller();
	void popup_installer();
};
