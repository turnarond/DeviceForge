# -*- coding: utf-8 -*-
"""分层守卫：禁止下层反向依赖 tools/ 或 ui 依赖 app/。

退出码：0 干净 / 1 命中违例或基线过期 / 2 扫描目录缺失 / 3 零证据。

已知限制：经 include 目录别名到达目标的裸包含（如 #include "FtpFileInfo.h"）
无法在不解析构建系统 include 路径的情况下静态判定，本守卫不覆盖。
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

# 禁止的依赖边：目标前缀 -> 不得包含它的源层（src/<层>/...）。
# tools/ 是 Tool 实现层；app/ 是装配根。
FORBIDDEN_EDGES = {
    "tools/": {"ui", "adapter", "transfer"},
    "app/": {"ui"},
}

INCLUDE_RE = re.compile(r'^\s*#\s*include\s+["<](?P<target>[^">]+)[">]')

# 基线：已知且暂不处理的违例边。双向校验——边消失也必须失败，防永久豁免。
# 当前为空：重构后禁止边为零；`task -> tools` 不在禁止规则内，故不登记。
KNOWN_EDGES = {}

EXIT_CLEAN = 0
EXIT_VIOLATION = 1
EXIT_MISSING_TARGET = 2
EXIT_NO_EVIDENCE = 3


def _rel(path: Path, root: Path) -> str:
    try:
        return path.relative_to(root).as_posix()
    except ValueError:
        return path.as_posix()


def _is_under(path: Path, root: Path) -> bool:
    try:
        path.relative_to(root)
        return True
    except ValueError:
        return False


def normalize_target(target: str) -> str:
    """include 目标归一为仓库根相对形式：反斜杠转 /，去 ./ ../ 与 src/ 前缀。"""
    t = target.strip().replace("\\", "/")
    changed = True
    while changed:
        changed = False
        if t.startswith("../"):
            t = t[3:]
            changed = True
        elif t.startswith("./"):
            t = t[2:]
            changed = True
    if t.startswith("src/"):
        t = t[4:]
    return t


def _layer_of(rel: str) -> str:
    parts = rel.split("/")
    return parts[1] if len(parts) > 2 and parts[0] == "src" else ""


def _is_forbidden(layer: str, target: str) -> bool:
    return any(layer in layers and target.startswith(prefix)
               for prefix, layers in FORBIDDEN_EDGES.items())


def _in_scope(file_rel: str, scanned: list[str]) -> bool:
    return any(file_rel == d or file_rel.startswith(d + "/") for d in scanned)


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

    if scan is None:
        src = root / "src"
        if not src.is_dir():
            return EXIT_MISSING_TARGET, {"reason": "扫描根不存在", "paths": [str(src)], "scanned": 0}
        dirs = scan_dirs(root)
    else:
        dirs = [Path(d).resolve() for d in scan]

    missing = [str(d) for d in dirs if not d.is_dir()]
    if missing:
        return EXIT_MISSING_TARGET, {"reason": "扫描目录不存在", "paths": missing, "scanned": 0}

    outside = [str(d) for d in dirs if not _is_under(d, root)]
    if outside:
        return EXIT_MISSING_TARGET, {"reason": "扫描目录不在 root 之下", "paths": outside, "scanned": 0}

    files = list(iter_source_files(dirs))
    if not files:
        return EXIT_NO_EVIDENCE, {"reason": "扫描文件数为 0", "paths": [str(d) for d in dirs], "scanned": 0}

    scanned_rels = [_rel(d, root) for d in dirs]
    violations = []
    seen = set()
    for path in files:
        rel = _rel(path, root)
        layer = _layer_of(rel)
        for lineno, line in enumerate(
            path.read_text(encoding="utf-8-sig", errors="replace").splitlines(), 1
        ):
            match = INCLUDE_RE.match(line)
            if not match:
                continue
            target = normalize_target(match.group("target"))
            if not _is_forbidden(layer, target):
                continue
            key = (rel, target)
            if key in edges:
                seen.add(key)
                continue
            violations.append({"file": rel, "line": lineno, "include": target})

    # 只对扫描范围内的基线边判过期：子集扫描不应因未扫到的边而红。
    stale = sorted(f"{f}: {t}" for f, t in edges
                   if _in_scope(f, scanned_rels) and (f, t) not in seen)
    scanned = len(files)
    if violations:
        return EXIT_VIOLATION, {"violations": violations, "staleKnownEdges": stale, "scanned": scanned}
    if stale:
        return EXIT_VIOLATION, {
            "violations": [],
            "staleKnownEdges": stale,
            "reason": "KNOWN_EDGES 基线过期：边已消失，请收缩基线",
            "scanned": scanned,
        }
    return EXIT_CLEAN, {
        "scanned": scanned,
        "staleKnownEdges": [],
        "knownEdges": sorted(f"{f}: {t}" for f, t in seen),
    }


def main(argv=None) -> int:
    for stream in (sys.stdout, sys.stderr):
        reconfigure = getattr(stream, "reconfigure", None)
        if reconfigure:
            reconfigure(encoding="utf-8", errors="replace")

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
        print("错误: " + report.get("reason", "扫描目标缺失") + ": " + ", ".join(report["paths"]))
    elif code == EXIT_NO_EVIDENCE:
        print("错误: 扫描文件数为 0（无证据即失败）")
    elif code == EXIT_CLEAN:
        print(f"OK: 扫描 {report['scanned']} 个文件，无越层依赖")
    return code


if __name__ == "__main__":
    sys.exit(main())
