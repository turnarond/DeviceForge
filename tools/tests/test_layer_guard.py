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

    # --- 基本行为 ---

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
        self.assertEqual(report["scanned"], 1)

    # --- 前缀/写法覆盖 ---

    def test_src_prefix_also_caught(self):
        self.write("src/adapter/bad.h", '#include "src/tools/FtpDeployTool/FtpFileInfo.h"\n')
        code, _ = layer_guard.check(self.root, known_edges={})
        self.assertEqual(code, layer_guard.EXIT_VIOLATION)

    def test_parent_prefix_also_caught(self):
        self.write("src/ui/bad.cpp", '#include "../tools/FtpDeployTool/FtpFileInfo.h"\n')
        code, _ = layer_guard.check(self.root, known_edges={})
        self.assertEqual(code, layer_guard.EXIT_VIOLATION)

    def test_angle_bracket_also_caught(self):
        self.write("src/adapter/bad.h", '#include <tools/FtpDeployTool/FtpFileInfo.h>\n')
        code, _ = layer_guard.check(self.root, known_edges={})
        self.assertEqual(code, layer_guard.EXIT_VIOLATION)

    def test_hash_space_include_caught(self):
        self.write("src/ui/odd.cpp", '# include "tools/FtpDeployTool/FtpFileInfo.h"\n')
        code, _ = layer_guard.check(self.root, known_edges={})
        self.assertEqual(code, layer_guard.EXIT_VIOLATION)

    def test_backslash_include_caught(self):
        self.write("src/ui/bs.cpp", '#include "tools\\FtpDeployTool\\FtpFileInfo.h"\n')
        code, _ = layer_guard.check(self.root, known_edges={})
        self.assertEqual(code, layer_guard.EXIT_VIOLATION)

    # --- 第二条规则：ui 不得依赖 app ---

    def test_ui_to_app_caught(self):
        self.write("src/ui/theme.cpp", '#include "app/ThemeTokens.h"\n')
        code, report = layer_guard.check(self.root, known_edges={})
        self.assertEqual(code, layer_guard.EXIT_VIOLATION)
        self.assertEqual(report["violations"][0]["include"], "app/ThemeTokens.h")

    def test_tools_dir_is_excluded(self):
        self.write("src/ui/a.cpp", '#include "common/x.h"\n')
        self.write("src/tools/x.cpp", '#include "tools/y.h"\n')
        code, report = layer_guard.check(self.root, known_edges={})
        self.assertEqual(code, layer_guard.EXIT_CLEAN)
        self.assertEqual(report["scanned"], 1)

    # --- BOM ---

    def test_utf8_bom_first_line_include(self):
        path = self.root / "src" / "ui" / "bom.cpp"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b'\xef\xbb\xbf#include "tools/FtpDeployTool/FtpFileInfo.h"\n')
        code, report = layer_guard.check(self.root, known_edges={})
        self.assertEqual(code, layer_guard.EXIT_VIOLATION)
        self.assertEqual(report["violations"][0]["file"], "src/ui/bom.cpp")
        self.assertEqual(report["violations"][0]["line"], 1)

    # --- 退出码 ---

    def test_missing_scan_dir(self):
        code, _ = layer_guard.check(self.root, [self.root / "src" / "nope"], known_edges={})
        self.assertEqual(code, layer_guard.EXIT_MISSING_TARGET)

    def test_src_root_missing_is_missing_target(self):
        other = self.root / "other"
        other.mkdir()
        code, _ = layer_guard.check(other, known_edges={})
        self.assertEqual(code, layer_guard.EXIT_MISSING_TARGET)

    def test_scan_dir_outside_root_rejected(self):
        with tempfile.TemporaryDirectory() as outside:
            code, _ = layer_guard.check(self.root, [Path(outside)], known_edges={})
            self.assertEqual(code, layer_guard.EXIT_MISSING_TARGET)

    def test_empty_dir_is_no_evidence(self):
        (self.root / "src" / "ui").mkdir()
        code, _ = layer_guard.check(self.root, known_edges={})
        self.assertEqual(code, layer_guard.EXIT_NO_EVIDENCE)

    # --- 基线（显式注入，不依赖生产常量）---

    def test_known_edge_allowed(self):
        edge = {("src/ui/legacy.cpp", "tools/legacy.h"): "known"}
        self.write("src/ui/legacy.cpp", '#include "tools/legacy.h"\n')
        code, report = layer_guard.check(self.root, known_edges=edge)
        self.assertEqual(code, layer_guard.EXIT_CLEAN)
        self.assertEqual(report["knownEdges"], ["src/ui/legacy.cpp: tools/legacy.h"])

    def test_stale_known_edge_fails(self):
        edge = {("src/ui/legacy.cpp", "tools/legacy.h"): "known"}
        # 必须扫描基线边所在层，过期判定才在范围内
        self.write("src/ui/other.cpp", '#include "common/x.h"\n')
        code, report = layer_guard.check(self.root, known_edges=edge)
        self.assertEqual(code, layer_guard.EXIT_VIOLATION)
        self.assertTrue(report["staleKnownEdges"])

    def test_subset_scan_does_not_report_out_of_scope_baseline(self):
        edge = {("src/adapter/legacy.h", "tools/legacy.h"): "known"}
        self.write("src/ui/a.cpp", '#include "common/x.h"\n')
        code, report = layer_guard.check(self.root, [self.root / "src" / "ui"], known_edges=edge)
        self.assertEqual(code, layer_guard.EXIT_CLEAN)
        self.assertEqual(report["staleKnownEdges"], [])

    def test_violation_and_stale_coexist(self):
        edge = {("src/adapter/legacy.h", "tools/legacy.h"): "known"}
        self.write("src/adapter/other.cpp", '#include "common/x.h"\n')
        self.write("src/ui/bad.cpp", '#include "tools/x.h"\n')
        code, report = layer_guard.check(self.root, known_edges=edge)
        self.assertEqual(code, layer_guard.EXIT_VIOLATION)
        self.assertEqual(len(report["violations"]), 1)
        self.assertTrue(report["staleKnownEdges"])

    # --- CLI 分派 ---

    def test_cli_dispatch(self):
        from devtools import cli
        self.write("src/ui/a.cpp", '#include "common/x.h"\n')
        self.assertEqual(cli.main(["layerguard", "--root", str(self.root)]), 0)


if __name__ == "__main__":
    unittest.main()
