# -*- coding: utf-8 -*-
"""分层守卫：禁止非 Tool 层反向依赖 src/tools/。

退出码：0 干净 / 1 命中违例或基线过期 / 2 扫描目录缺失 / 3 零证据。
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

DEFAULT_ROOT = Path(__file__).resolve().parents[2]
EXCLUDED_TOP_DIRS = {"tools", "app", "tests", "thirdparty"}
SOURCE_SUFFIXES = {".h", ".hpp", ".c", ".cc", ".cpp", ".cxx"}
INCLUDE_RE = re.compile(
    r'^\s*#include\s+["<](?:\.\./)*(?:src/)?(?P<target>tools/[^">]+)[">]'
)

# 基线：已知且暂不处理的边。双向校验——边消失也必须失败，防永久豁免。
KNOWN_EDGES = {
    ("src/task/TaskCenterWidget.cpp", "tools/FtpDeployTool/DeployReport.h"):
        "任务中心复用部署报告类型；待部署域切片迁移",
}

EXIT_CLEAN = 0
EXIT_VIOLATION = 1
EXIT_MISSING_TARGET = 2
EXIT_NO_EVIDENCE = 3


def _rel(path: Path, root: Path) -> str:
    try:
        return path.relative_to(root).as_posix()
    except ValueError:
        return path.as_posix()


def scan_dirs(root: Path) -> list[Path]:
    src = root / "src"
    if not src.is_dir():
        return []
    return sorted(p for p in src.iterdir() if p.is_dir() and p.name not in EXCLUDED_TOP_DIRS)


def iter_source_files(dirs: list[Path]):
    for directory in dirs:
        for path in sorted(directory.rglob("*")):
            if path.is_file() and path.suffix in SOURCE_SUFFIXES:
                yield path


def check(root: Path, scan=None, known_edges=None) -> tuple[int, dict]:
    root = Path(root).resolve()
    edges = dict(KNOWN_EDGES if known_edges is None else known_edges)
    dirs = [Path(d) for d in scan] if scan is not None else scan_dirs(root)

    missing = [str(d) for d in dirs if not d.is_dir()]
    if missing:
        return EXIT_MISSING_TARGET, {"reason": "扫描目录不存在", "paths": missing}

    files = list(iter_source_files(dirs))
    if not files:
        return EXIT_NO_EVIDENCE, {"reason": "扫描文件数为 0", "paths": [str(d) for d in dirs]}

    violations = []
    seen = set()
    for path in files:
        rel = _rel(path, root)
        for lineno, line in enumerate(
            path.read_text(encoding="utf-8-sig", errors="replace").splitlines(), 1
        ):
            match = INCLUDE_RE.match(line)
            if not match:
                continue
            target = match.group("target")
            key = (rel, target)
            if key in edges:
                seen.add(key)
                continue
            violations.append({"file": rel, "line": lineno, "include": target})

    stale = sorted(f"{f}: {t}" for f, t in edges if (f, t) not in seen)
    if violations:
        return EXIT_VIOLATION, {"violations": violations, "staleKnownEdges": stale}
    if stale:
        return EXIT_VIOLATION, {
            "violations": [],
            "staleKnownEdges": stale,
            "reason": "KNOWN_EDGES 基线过期：边已消失，请收缩基线",
        }
    return EXIT_CLEAN, {
        "scanned": len(files),
        "knownEdges": sorted(f"{f}: {t}" for f, t in seen),
    }


def main(argv=None) -> int:
    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(encoding="utf-8", errors="replace")

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", default=str(DEFAULT_ROOT), help="仓库根目录")
    parser.add_argument("--scan-dirs", nargs="*", default=None,
                        help="扫描目录（默认 src 下除 tools/app/tests/thirdparty 外的全部层）")
    parser.add_argument("--json", action="store_true", help="JSON 输出")
    args = parser.parse_args(argv)

    root = Path(args.root).resolve()
    scan = None
    if args.scan_dirs:
        scan = [Path(p) if Path(p).is_absolute() else root / p for p in args.scan_dirs]
    code, report = check(root, scan)

    if args.json:
        print(json.dumps({"exit": code, **report}, ensure_ascii=False))
        return code

    for item in report.get("violations", []):
        print(f"{item['file']}:{item['line']}: 反向依赖 {item['include']}")
    for edge in report.get("staleKnownEdges", []):
        print(f"KNOWN_EDGE 过期: {edge}（边已消失，请收缩基线）")
    if code == EXIT_MISSING_TARGET:
        print("错误: 扫描目录不存在: " + ", ".join(report["paths"]))
    elif code == EXIT_NO_EVIDENCE:
        print("错误: 扫描文件数为 0（无证据即失败）")
    elif code == EXIT_CLEAN:
        print(f"OK: 扫描 {report['scanned']} 个文件，无越层依赖")
    return code


if __name__ == "__main__":
    sys.exit(main())
