
import ctypes
lib = ctypes.WinDLL(r"E:\godot-dev\astra-engine\bin\godot.windows.editor.x86_64.mono.console.exe")
# enumerate exports via the export table
import struct
h = ctypes.windll.kernel32
base = h.GetModuleHandleW(None)
# use the export directory of the loaded module
pe = lib._handle
# simpler: use pefile if available
try:
    import pefile
    pe2 = pefile.PE(r"E:\godot-dev\astra-engine\bin\godot.windows.editor.x86_64.mono.console.exe")
    names = [e.ordinal for e in []]
    if hasattr(pe2, "DIRECTORY_ENTRY_EXPORT"):
        exports = [e.name.decode() if e.name else str(e.ordinal) for e in pe2.DIRECTORY_ENTRY_EXPORT.symbols]
        print("total exports:", len(exports))
        astra = [n for n in exports if "astra" in n.lower() or "arch" in n.lower()]
        print("astra exports:", astra[:40])
        print("sample:", exports[:10])
    else:
        print("no export dir")
except ImportError:
    print("no pefile; fallback")
