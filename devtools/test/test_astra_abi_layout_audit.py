import importlib.util
from pathlib import Path
import unittest


MODULE_PATH = Path(__file__).with_name("astra_abi_layout_audit.py")
SPEC = importlib.util.spec_from_file_location("astra_abi_layout_audit", MODULE_PATH)
audit = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(audit)

ROOT = MODULE_PATH.parents[2]


class AstraAbiLayoutAuditTests(unittest.TestCase):
    def test_every_exported_struct_has_a_matching_native_guard(self):
        result = audit.audit(ROOT)

        self.assertEqual({}, result["missing_native"])
        self.assertEqual({}, result["wrong_native_size"])
        self.assertEqual({}, result["missing_manifest"])
        self.assertEqual({}, result["unexpected_manifest"])

    def test_header_inventory_contains_81_structs(self):
        declarations = audit.declared_structs(ROOT)

        self.assertEqual(81, len(declarations))
        self.assertEqual("astra_animation", declarations["AstraSpringNodeState"])
        self.assertEqual("astra_voxel", declarations["AstraVoxelHeightfieldChunkDesc"])

    def test_managed_mirror_manifest_covers_70_built_structs(self):
        mirrors = audit.managed_mirrors(ROOT)

        self.assertEqual(70, len(mirrors))
        self.assertEqual("Astra.Particles", mirrors["AstraParticlesTelemetryPod"]["assembly"])
        self.assertEqual("ParticleTelemetry", mirrors["AstraParticlesTelemetryPod"]["managed"])
        self.assertEqual(88, mirrors["AstraParticlesTelemetryPod"]["size"])


if __name__ == "__main__":
    unittest.main()
