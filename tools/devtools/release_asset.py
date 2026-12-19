# -*- coding: utf-8 -*-
"""发布资产管理：生成 / 校验 / 上传 zip 与 SHA256SUMS。

信任链：Release 资产 ``SHA256SUMS``（清单）→ 其中 zip 的 SHA256 → 客户端
``UpdateChecker`` 下载后校验。本工具保证「清单与 zip 同源、同名唯一、大小写归一」，
避免发布侧出现缺清单、缺包或清单与包不一致。

用法（仓库根目录执行）：
    python tools/devtools/release_asset.py --zip dist/DeviceForge-vX.Y.Z-win64.zip
    python tools/devtools/release_asset.py --check vX.Y.Z --zip dist/DeviceForge-vX.Y.Z-win64.zip
    python tools/devtools/release_asset.py --upload vX.Y.Z --zip dist/DeviceForge-vX.Y.Z-win64.zip

退出码：0 成功 / 1 校验失败或外部命令失败 / 2 参数错误。
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import List, Optional

HEX64 = re.compile(r"^[0-9a-fA-F]{64}$")
SUMS_NAME = "SHA256SUMS"
_CHUNK = 1024 * 1024


# ---------------------------------------------------------------- 纯逻辑

def _validate_digest(digest: str) -> str:
    """校验 64 位十六进制并归一为小写；否则 ValueError。"""
    if not HEX64.match(digest or ""):
        raise ValueError(f"SHA256 哈希格式错误: {digest!r}")
    return digest.lower()


def format_sha256sums(name: str, digest: str) -> str:
    """生成单行清单（与 sha256sum 工具同格式：小写 hex + 两空格 + 文件名）。"""
    return f"{_validate_digest(digest)}  {name}\n"


def parse_sha256sums(text: str, name: str) -> str:
    """从清单文本解析 name 的 SHA256。

    空行与 ``#`` 注释行跳过；每行 ``<hex> <文件名>``（文件名可带 ``*`` 二进制标记）。
    name 缺失、行格式错误或同名条目值冲突均抛 ``ValueError``；返回小写 hex。
    """
    found: List[str] = []
    for raw in (text or "").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        parts = line.split(None, 1)
        if len(parts) != 2:
            raise ValueError(f"SHA256SUMS 行格式错误: {line}")
        digest, entry = parts[0], parts[1].strip()
        if entry.startswith("*"):
            entry = entry[1:]
        digest = _validate_digest(digest)
        if entry == name:
            found.append(digest)
    if not found:
        raise ValueError(f"SHA256SUMS 中没有 {name}")
    if any(h != found[0] for h in found[1:]):
        raise ValueError(f"SHA256SUMS 中 {name} 有冲突条目")
    return found[0]


def asset_names_from_json(text: str) -> List[str]:
    """从 ``gh release view --json assets`` 输出提取资产名。

    主形态是对象 ``{"assets": [{"name": ...}]}``（gh 实测输出）；裸列表作防御兼容。
    条目缺 ``name`` 或 ``name`` 非字符串时跳过。
    """
    data = json.loads(text or "[]")
    items = data.get("assets", []) if isinstance(data, dict) else data
    if not isinstance(items, list):
        return []
    names: List[str] = []
    for item in items:
        if isinstance(item, dict):
            name = item.get("name")
            if isinstance(name, str):
                names.append(name)
    return names


def check_release_assets(asset_names: List[str], sums_text: str, zip_name: str,
                         local_digest: Optional[str] = None) -> List[str]:
    """校验 Release 资产集合与清单；返回错误列表（空列表即通过）。"""
    names = set(asset_names or [])
    errors: List[str] = []

    if zip_name not in names:
        errors.append(f"Release 资产缺少 {zip_name}")
    if SUMS_NAME not in names:
        errors.append(f"Release 资产缺少 {SUMS_NAME}")

    if (sums_text or "").strip():
        try:
            listed = parse_sha256sums(sums_text, zip_name)
        except ValueError as exc:
            errors.append(str(exc))
        else:
            if local_digest is not None:
                if not HEX64.match(local_digest):
                    errors.append(f"本地 SHA256 格式错误: {local_digest!r}")
                elif listed != local_digest.lower():
                    errors.append(
                        f"SHA256 不匹配: {zip_name} 清单 {listed} 实际 {local_digest.lower()}")
    elif local_digest is not None and SUMS_NAME in names:
        errors.append(f"{SUMS_NAME} 内容为空")

    return errors


# ---------------------------------------------------------------- IO / CLI

def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(_CHUNK), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _run_gh(args: List[str]) -> subprocess.CompletedProcess:
    # 读侧显式 UTF-8：不依赖 locale 默认值（见 tools/devtools/AGENTS.md 第 6 条）。
    return subprocess.run(["gh", *args], capture_output=True,
                          encoding="utf-8", errors="replace")


def _asset_names(tag: str) -> List[str]:
    proc = _run_gh(["release", "view", tag, "--json", "assets"])
    if proc.returncode != 0:
        raise RuntimeError(f"gh release view 失败: {proc.stderr.strip() or proc.stdout.strip()}")
    return asset_names_from_json(proc.stdout)


def _sums_path(zip_path: Path, out_path: Optional[Path]) -> Path:
    return out_path if out_path is not None else zip_path.with_name(SUMS_NAME)


def _write_sums(zip_path: Path, out_path: Optional[Path]) -> int:
    if not zip_path.is_file():
        print(f"错误: zip 不存在: {zip_path}")
        return 1
    digest = sha256_file(zip_path)
    sums_path = _sums_path(zip_path, out_path)
    with open(sums_path, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(format_sha256sums(zip_path.name, digest))
    print(f"已写入 {sums_path}: {digest}  {zip_path.name}")
    return 0


def _check(zip_path: Optional[Path], tag: str) -> int:
    try:
        names = _asset_names(tag)
    except (RuntimeError, ValueError) as exc:
        print(f"错误: {exc}")
        return 1
    if zip_path is None:
        print(f"Release {tag} 资产: {', '.join(names) or '（无）'}")
        return 0
    if not zip_path.is_file():
        print(f"错误: zip 不存在: {zip_path}")
        return 1

    digest = sha256_file(zip_path)
    sums_text = ""
    if SUMS_NAME in names:
        with tempfile.TemporaryDirectory() as tmp:
            target = Path(tmp) / SUMS_NAME
            proc = _run_gh(["release", "download", tag, "-p", SUMS_NAME, "-O", str(target)])
            if proc.returncode != 0:
                print(f"错误: 下载 {SUMS_NAME} 失败: "
                      f"{proc.stderr.strip() or proc.stdout.strip()}")
                return 1
            sums_text = target.read_text(encoding="utf-8", errors="replace")

    errors = check_release_assets(names, sums_text, zip_path.name, digest)
    if errors:
        for err in errors:
            print(f"[FAIL] {err}")
        return 1
    print(f"[OK] Release {tag} 资产一致: {zip_path.name} {digest}")
    return 0


def _upload(zip_path: Path, tag: str, out_path: Optional[Path]) -> int:
    sums_path = _sums_path(zip_path, out_path)
    for path in (zip_path, sums_path):
        if not path.is_file():
            print(f"错误: 文件不存在: {path}")
            return 1
    proc = _run_gh(["release", "upload", tag, str(zip_path), str(sums_path), "--clobber"])
    if proc.returncode != 0:
        print(f"错误: 上传失败: {proc.stderr.strip() or proc.stdout.strip()}")
        return 1
    print(f"[OK] 已上传 {zip_path.name} 与 {sums_path.name} 到 {tag}")
    return 0


def main(argv: Optional[List[str]] = None) -> int:
    for stream in (sys.stdout, sys.stderr):
        reconfigure = getattr(stream, "reconfigure", None)
        if reconfigure:
            reconfigure(encoding="utf-8", errors="replace")

    ap = argparse.ArgumentParser(description="发布资产：生成 / 校验 / 上传 zip + SHA256SUMS")
    ap.add_argument("--zip", help="portable zip 路径")
    ap.add_argument("--check", metavar="TAG", help="校验 GitHub Release 资产")
    ap.add_argument("--upload", metavar="TAG", help="上传资产到 GitHub Release")
    ap.add_argument("--out", help=f"{SUMS_NAME} 路径（默认与 zip 同目录）")
    args = ap.parse_args(argv)

    if args.check and args.upload:
        ap.error("--check 与 --upload 不能同时使用")
    if args.upload and not args.zip:
        ap.error("--upload 需要 --zip")
    out_path = Path(args.out) if args.out else None
    zip_path = Path(args.zip) if args.zip else None

    if zip_path is not None and not (args.check or args.upload):
        return _write_sums(zip_path, out_path)
    if args.check:
        return _check(zip_path, args.check)
    if args.upload:
        return _upload(zip_path, args.upload, out_path)
    ap.error("需要 --zip（生成清单）、--check TAG 或 --upload TAG")
    return 2


if __name__ == "__main__":
    sys.exit(main())
