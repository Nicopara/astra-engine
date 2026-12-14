import importlib.util
from pathlib import Path
import unittest


MODULE_PATH = Path(__file__).with_name("astra_abi_export_audit.py")
SPEC = importlib.util.spec_from_file_location("astra_abi_export_audit", MODULE_PATH)
audit = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(audit)

ROOT = MODULE_PATH.parents[2]


class AstraAbiExportAuditTests(unittest.TestCase):
    def test_headers_declare_254_exports_across_16_modules(self):
        declarations = audit.declared_exports(ROOT)

        self.assertEqual(16, len(declarations))
        self.assertEqual(254, sum(map(len, declarations.values())))
        self.assertIn("astra_animation_abi_version", declarations["astra_animation"])
        self.assertIn("astra_animation_blend_poses", declarations["astra_animation"])
        self.assertIn("astra_net_abi_version", declarations["astra_net"])
        self.assertIn("astra_pcg_abi_version", declarations["astra_pcg"])
        self.assertIn("astra_world_abi_version", declarations["astra_world"])

    def test_diff_reports_missing_and_unexpected_exports(self):
        expected = {"astra_test": ["astra_test_a", "astra_test_b"]}
        actual = ["astra_test_b", "astra_test_unexpected"]

        result = audit.diff_exports(expected, actual)

        self.assertEqual(["astra_test_a"], result["missing"]["astra_test"])
        self.assertEqual(["astra_test_unexpected"], result["unexpected"])
        self.assertEqual(1, result["found"])
        self.assertEqual(2, result["expected"])

    def test_console_launcher_is_rejected_as_audit_target(self):
        with self.assertRaisesRegex(ValueError, "main executable"):
            audit.validate_executable(Path("godot.windows.editor.x86_64.mono.console.exe"))

    def test_main_executable_is_accepted(self):
        path = Path("godot.windows.editor.x86_64.mono.exe")

        self.assertEqual(path, audit.validate_executable(path))

    def test_pe_parser_reads_export_names_using_raw_data_pointers(self):
        import struct
        import tempfile

        data = bytearray(0x500)
        data[:2] = b"MZ"
        struct.pack_into("<I", data, 0x3C, 0x40)
        data[0x40:0x44] = b"PE\0\0"
        struct.pack_into("<HHIIIHH", data, 0x44, 0x8664, 1, 0, 0, 0, 240, 0x22)
        optional = 0x58
        struct.pack_into("<H", data, optional, 0x20B)
        struct.pack_into("<II", data, optional + 112, 0x1000, 0x1000)
        section = 0x148
        struct.pack_into("<IIII", data, section + 8, 0x1000, 0x1000, 0x1000, 0x400)

        export = 0x400
        struct.pack_into("<II", data, export + 20, 2, 2)
        struct.pack_into("<II", data, export + 28, 0x1030, 0x1040)
        struct.pack_into("<II", data, 0x440, 0x1060, 0x1070)
        struct.pack_into("<HH", data, 0x430, 0, 1)
        data[0x460 : 0x460 + 9] = b"astra_a\0\0"
        data[0x470 : 0x470 + 9] = b"astra_b\0\0"

        with tempfile.TemporaryDirectory() as directory:
            executable = Path(directory) / "test.mono.exe"
            executable.write_bytes(data)

            self.assertEqual(["astra_a", "astra_b"], audit.pe_export_names(executable))


if __name__ == "__main__":
    unittest.main()
