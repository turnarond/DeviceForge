# -*- coding: utf-8 -*-
"""开发工具集统一命令行入口。

用法（仓库根目录执行）：
    python tools/devtools/cli.py versioncheck [--root <dir>]
    python tools/devtools/cli.py smoke <exe> [--timeout 秒] [--title 标题]
    python tools/devtools/cli.py ftpguard [--source <cpp>] [--assembler <名>]
    python tools/devtools/cli.py layerguard [--root <dir>] [--json]
    python tools/devtools/cli.py release-asset --zip <zip> [--out <SHA256SUMS>]
    python tools/devtools/cli.py release-asset --check <tag> [--zip <zip>]
    python tools/devtools/cli.py release-asset --upload <tag> --zip <zip>
"""
import os
import sys

# 支持直接运行（python tools/devtools/cli.py）与模块运行（python -m devtools.cli）
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

import argparse  # noqa: E402

from devtools import (  # noqa: E402
    ftpguard,
    layer_guard,
    release_asset,
    smoke,
    theme_guard,
    versioncheck,
)


def build_parser() -> argparse.ArgumentParser:
    ap = argparse.ArgumentParser(prog="devtools", description="DeviceForge 开发工具集")
    sub = ap.add_subparsers(dest="command", required=True)

    vc = sub.add_parser("versioncheck", help="版本一致性校验（规范第 2、10 条）")
    vc.add_argument("--root", default=".", help="仓库根目录（默认当前目录）")

    sm = sub.add_parser("smoke", help="UI 冒烟（启动→主窗口→优雅退出，规范第 16 条）")
    sm.add_argument("exe", help="可执行文件路径")
    sm.add_argument("--timeout", type=float, default=30.0, help="等待主窗口超时秒数（默认 30）")
    sm.add_argument("--title", default="DeviceForge", help="主窗口标题包含关键字（默认 DeviceForge）")

    fg = sub.add_parser("ftpguard",
                        help="SylixOS FTP 三禁单源静态守卫（AGENTS.md 反模式 / GitHub #59）")
    fg.add_argument("--source", default=str(ftpguard.DEFAULT_SOURCE),
                    help="待检源码（默认 src/adapter/FtpAdapter.cpp）")
    fg.add_argument("--assembler", default=ftpguard.DEFAULT_ASSEMBLER,
                    help="单源装配函数名（默认 setupCommonOpts）")

    tg = sub.add_parser("theme-guard",
                        help="旧色值静态守卫（Instrument 视觉语言；src/ 下不得残留旧色值）")
    tg.add_argument("--root", default=".", help="仓库根目录（默认当前目录）")
    tg.add_argument("--scan-dirs", default=theme_guard.DEFAULT_SCAN_DIRS,
                    help="相对根目录的扫描目录，逗号分隔（默认 src）")

    lg = sub.add_parser("layerguard",
                        help="分层守卫：禁止下层反向依赖 tools/ 或 ui 依赖 app/（退出码 0/1/2/3）")
    lg.add_argument("--root", default=".", help="仓库根目录（默认当前目录）")
    lg.add_argument("--json", action="store_true", help="JSON 输出")

    ra = sub.add_parser("release-asset",
                        help="发布资产：生成/校验/上传 zip + SHA256SUMS（OTA 可信链发布侧）")
    ra.add_argument("--zip", help="portable zip 路径")
    ra.add_argument("--check", metavar="TAG", help="校验 GitHub Release 资产")
    ra.add_argument("--upload", metavar="TAG", help="上传资产到 GitHub Release")
    ra.add_argument("--out", help="SHA256SUMS 路径（默认与 zip 同目录）")

    return ap


def main(argv: list = None) -> int:
    args = build_parser().parse_args(argv)
    if args.command == "versioncheck":
        return versioncheck.main(["--root", args.root])
    if args.command == "smoke":
        result = smoke.SmokeRunner(args.exe, timeout=args.timeout, title=args.title).run()
        print(result.message)
        return 0 if result.ok else 1
    if args.command == "ftpguard":
        return ftpguard.main(["--source", args.source, "--assembler", args.assembler])
    if args.command == "theme-guard":
        return theme_guard.main(["--root", args.root, "--scan-dirs", args.scan_dirs])
    if args.command == "layerguard":
        lg_argv = ["--root", args.root] + (["--json"] if args.json else [])
        return layer_guard.main(lg_argv)
    if args.command == "release-asset":
        ra_argv = []
        for flag, value in (("--zip", args.zip), ("--check", args.check),
                            ("--upload", args.upload), ("--out", args.out)):
            if value:
                ra_argv += [flag, value]
        return release_asset.main(ra_argv)
    return 2


if __name__ == "__main__":
    sys.exit(main())
