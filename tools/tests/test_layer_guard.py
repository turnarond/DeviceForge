# -*- coding: utf-8 -*-
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import devtools.layer_guard as layer_guard  # noqa: E402


class LayerGuardTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        (self.root / "src").mkdir()

    def tearDown(self):
        self.tmp.cleanup()

    def write(self, rel, text):
        path = self.root / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")
        return path

    def test_clean_tree(self):
        self.write("src/ui/a.cpp", '#include "common/x.h"\n')
        code, report = layer_guard.check(self.root, known_edges={})
        self.assertEqual(code, layer_guard.EXIT_CLEAN)
        self.assertEqual(report["scanned"], 1)

    def test_violation_names_file_and_line(self):
        self.write("src/ui/bad.cpp", '// x\n#include "tools/FtpDeployTool/FtpFileInfo.h"\n')
        code, report = layer_guard.check(self.root, known_edges={})
        self.assertEqual(code, layer_guard.EXIT_VIOLATION)
        self.assertEqual(report["violations"][0]["file"], "src/ui/bad.cpp")
        self.assertEqual(report["violations"][0]["line"], 2)

    def test_src_prefix_also_caught(self):
        self.write("src/adapter/bad.h", '#include "src/tools/FtpDeployTool/FtpFileInfo.h"\n')
        code, _ = layer_guard.check(self.root, known_edges={})
        self.assertEqual(code, layer_guard.EXIT_VIOLATION)

    def test_utf8_bom_first_line_include(self):
        path = self.root / "src" / "ui" / "bom.cpp"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b'\xef\xbb\xbf#include "tools/FtpDeployTool/FtpFileInfo.h"\n')
        code, report = layer_guard.check(self.root, known_edges={})
        self.assertEqual(code, layer_guard.EXIT_VIOLATION)
        self.assertEqual(report["violations"][0]["file"], "src/ui/bom.cpp")
        self.assertEqual(report["violations"][0]["line"], 1)

    def test_missing_scan_dir(self):
        code, _ = layer_guard.check(self.root, [self.root / "src" / "nope"], known_edges={})
        self.assertEqual(code, layer_guard.EXIT_MISSING_TARGET)

    def test_empty_dir_is_no_evidence(self):
        (self.root / "src" / "ui").mkdir()
        code, _ = layer_guard.check(self.root, known_edges={})
        self.assertEqual(code, layer_guard.EXIT_NO_EVIDENCE)

    def test_known_edge_allowed(self):
        self.write("src/task/TaskCenterWidget.cpp",
                   '#include "tools/FtpDeployTool/DeployReport.h"\n')
        code, _ = layer_guard.check(self.root)
        self.assertEqual(code, layer_guard.EXIT_CLEAN)

    def test_stale_known_edge_fails(self):
        self.write("src/ui/a.cpp", '#include "common/x.h"\n')
        code, report = layer_guard.check(self.root)
        self.assertEqual(code, layer_guard.EXIT_VIOLATION)
        self.assertTrue(report["staleKnownEdges"])


if __name__ == "__main__":
    unittest.main()
