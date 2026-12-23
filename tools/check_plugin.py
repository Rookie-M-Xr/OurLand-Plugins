#!/usr/bin/env python3
"""
OurLand 插件元数据、ABI 兼容性与打包安全校验工具（纯 Python 标准库）。

用法：
  python tools/check_plugin.py <插件目录 或 .zip 路径> [--host-abi 1.0.0] [--host-version 1.2.2]
  python tools/check_plugin.py --all examples official
"""

import argparse
from datetime import datetime
import json
import os
import re
import sys
import zipfile
from pathlib import Path
from typing import List, Tuple

HOST_API_VERSION = 1
MAX_MANIFEST_BYTES = 64 * 1024
MAX_ZIP_BYTES = 32 * 1024 * 1024
MAX_EXTRACTED_BYTES = 64 * 1024 * 1024
MAX_FILE_COUNT = 500
PLUGIN_ID_RE = re.compile(r"^[a-z0-9][a-z0-9._-]{1,63}$")
SEMVER_RE = re.compile(r"^(\d+)\.(\d+)\.(\d+)(?:[-+].*)?$")
VALID_RUNTIMES = {"d1", "declarative", "d2", "process", "d3", "native"}
VALID_DETAIL_KINDS = {"service", "card", "window", "fullcard", "full_card", "page"}
VALID_SETTING_TYPES = {"string", "number", "boolean", "select", "secret"}


def parse_semver(v: str) -> Tuple[int, int, int]:
    m = SEMVER_RE.match(v.strip())
    if not m:
        raise ValueError(f"非法 SemVer 版本号: {v!r}")
    return int(m.group(1)), int(m.group(2)), int(m.group(3))


def is_safe_rel_path(rel: str) -> bool:
    s = rel.strip()
    if not s or len(s) > 260:
        return False
    if s.startswith("/") or s.startswith("\\") or ":" in s:
        return False
    if any(ord(ch) < 0x20 for ch in s):
        return False
    parts = [p for p in s.replace("\\", "/").split("/") if p]
    if not parts:
        return False
    return all(p not in (".", "..") for p in parts)


def parse_d3_abi(val) -> Tuple[int, int]:
    if isinstance(val, bool):
        raise ValueError(f"非法 d3.abiVersion: {val!r}")
    if isinstance(val, int):
        if val < 0:
            raise ValueError(f"非法 d3.abiVersion: {val!r}")
        return (val // 1000, val % 1000) if val >= 1000 else (val, 0)
    if isinstance(val, str):
        s = val.strip()
        m = re.match(r"^[vV]?(\d+)(?:\.(\d+))?$", s)
        if not m:
            raise ValueError(f"非法 d3.abiVersion: {val!r}")
        if m.group(2) is None:
            encoded = int(m.group(1))
            return (encoded // 1000, encoded % 1000) if encoded >= 1000 else (encoded, 0)
        maj, minor = int(m.group(1)), int(m.group(2))
        if minor >= 1000:
            raise ValueError(f"非法 d3.abiVersion 次版本: {val!r}")
        return maj, minor
    raise ValueError(f"非法 d3.abiVersion 类型: {val!r}")


def check_manifest_obj(
    obj: dict,
    plugin_root: Path,
    host_abi: Tuple[int, int, int],
    host_ver: Tuple[int, int, int],
    is_official: bool,
    host_d3_abi: Tuple[int, int] = (4, 0),
) -> Tuple[List[str], List[str]]:
    errors: List[str] = []
    warnings: List[str] = []

    pid = str(obj.get("id", "")).strip()
    if not PLUGIN_ID_RE.match(pid) or ".." in pid:
        errors.append(f"id 非法（需匹配 ^[a-z0-9][a-z0-9._-]{{1,63}}$ 且不含 '..'）: {pid!r}")

    name = str(obj.get("name", "")).strip()
    if not name:
        errors.append("name 不能为空")
    # name: at most 16 Unicode code points (host shows it on one line and rejects longer names).
    name_chars = sum(1 for ch in name if not (0xDC00 <= ord(ch) <= 0xDFFF))
    if name and name_chars > 16:
        errors.append(f"name 超过 16 个字符（当前 {name_chars} 个）: {name!r}")

    # releaseDate: optional, strict yyyy-MM-dd. Host silently ignores invalid values,
    # so report them here to help authors notice.
    if "releaseDate" in obj and obj["releaseDate"] is not None:
        rd_raw = obj["releaseDate"]
        if not isinstance(rd_raw, str):
            errors.append("releaseDate 必须是字符串（yyyy-MM-dd）")
        else:
            rd = rd_raw.strip()
            if rd:
                valid = re.fullmatch(r"[0-9]{4}-[0-9]{2}-[0-9]{2}", rd) is not None
                if valid:
                    try:
                        datetime.strptime(rd, "%Y-%m-%d")
                    except ValueError:
                        valid = False
                if not valid:
                    errors.append(f"releaseDate 格式非法（须为严格的 yyyy-MM-dd，如 2026-12-22）: {rd!r}")

    ver = str(obj.get("version", "")).strip()
    if not ver:
        warnings.append("未填写 version，宿主将默认视为 0.1.0")
    else:
        try:
            parse_semver(ver)
        except ValueError as e:
            warnings.append(str(e))

    # 1. 宿主当前强制校验的整数 apiVersion（对应 ABI Major）
    if "apiVersion" not in obj:
        warnings.append("未显式声明 apiVersion（建议明确填写 'apiVersion': 1）")
    api_ver = obj.get("apiVersion", HOST_API_VERSION)
    if not isinstance(api_ver, int) or api_ver != host_abi[0]:
        errors.append(f"ABI 主版本不兼容：apiVersion={api_ver!r}，宿主支持 {host_abi[0]}")

    # 2. 扩展 ABI 次版本校验（SDK 规范前瞻字段，供工具与未来宿主校验）
    abi_ver_str = str(obj.get("abiVersion", "")).strip()
    if abi_ver_str:
        try:
            p_maj, p_min, _ = parse_semver(abi_ver_str)
            if p_maj != host_abi[0]:
                errors.append(f"abiVersion 主版本不兼容：{abi_ver_str} vs 宿主 {host_abi[0]}.{host_abi[1]}.{host_abi[2]}")
            elif p_min > host_abi[1]:
                errors.append(f"插件 abiVersion 次版本({p_min}) 高于宿主({host_abi[1]})")
        except ValueError as e:
            errors.append(str(e))

    min_abi_minor = obj.get("minAbiMinor")
    if isinstance(min_abi_minor, int) and min_abi_minor > host_abi[1]:
        errors.append(f"minAbiMinor={min_abi_minor} 高于宿主当前 ABI Minor={host_abi[1]}")

    max_abi_minor = obj.get("maxAbiMinor")
    if isinstance(max_abi_minor, int) and max_abi_minor > 0 and host_abi[1] > max_abi_minor:
        errors.append(f"宿主 ABI Minor={host_abi[1]} 超过插件 maxAbiMinor={max_abi_minor}")

    # 3. minHostVersion 校验
    min_host = str(obj.get("minHostVersion", "")).strip()
    if min_host:
        try:
            if host_ver < parse_semver(min_host):
                errors.append(f"需要 OurLand >= {min_host}（当前模拟宿主 {host_ver[0]}.{host_ver[1]}.{host_ver[2]}）")
        except ValueError as e:
            errors.append(f"minHostVersion 格式非法: {e}")

    # 4. runtime / detailKind
    runtime = str(obj.get("runtime", "")).strip().lower()
    if runtime not in VALID_RUNTIMES:
        errors.append(f"未知 runtime（仅支持 d1 / d2 / d3）: {runtime!r}")

    detail = str(obj.get("detailKind", "")).strip().lower()
    if not detail and isinstance(obj.get("detail"), dict):
        detail = str(obj["detail"].get("kind", "")).strip().lower()
    if detail and detail not in VALID_DETAIL_KINDS:
        errors.append(f"未知 detailKind: {detail!r}")

    # 5. icon 路径安全
    icon = str(obj.get("icon", "")).strip()
    if icon and not is_safe_rel_path(icon):
        errors.append(f"icon 路径不安全: {icon!r}")

    # 6. nativeBridge 权限守卫
    native_bridge = str(obj.get("nativeBridge", "")).strip()
    if native_bridge and not is_official:
        warnings.append(f"第三方插件声明了 nativeBridge={native_bridge!r}，宿主加载时将自动剥离该字段")

    # 7. settings schema
    settings = obj.get("settings", [])
    if isinstance(settings, list):
        seen_keys = set()
        for idx, item in enumerate(settings):
            if not isinstance(item, dict):
                errors.append(f"settings[{idx}] 必须是 JSON 对象")
                continue
            key = str(item.get("key", "")).strip()
            stype = str(item.get("type", "string")).strip().lower()
            if not key:
                errors.append(f"settings[{idx}] 缺少 key")
            elif key in seen_keys:
                errors.append(f"settings 存在重复 key: {key!r}")
            seen_keys.add(key)
            if stype not in VALID_SETTING_TYPES:
                errors.append(f"settings[{idx}] 不支持的 type: {stype!r}")

    # 8. runtime 专项检查
    if runtime in {"d1", "declarative"}:
        d1 = obj.get("d1", {})
        if not isinstance(d1, dict):
            errors.append("d1 必须是对象")
        else:
            url = str(d1.get("url", "")).strip()
            if not native_bridge:
                if not url.lower().startswith("https://"):
                    errors.append(f"D1 插件 url 必须以 https:// 开头: {url!r}")
                allowed = d1.get("allowedDomains", [])
                if not isinstance(allowed, list) or not allowed:
                    errors.append("D1 插件必须声明非空 d1.allowedDomains 白名单")
    elif runtime in {"d2", "process"}:
        d2 = obj.get("d2", {})
        if not isinstance(d2, dict):
            errors.append("d2 必须是对象")
        else:
            exe = str(d2.get("executable", "")).strip()
            if not exe or not is_safe_rel_path(exe):
                errors.append(f"d2.executable 必须为合法相对路径: {exe!r}")
            elif plugin_root.exists() and not (plugin_root / exe).exists():
                warnings.append(f"源码目录尚未编译生成 {exe}（打包分发前请先编译）")
            prompt = str(d2.get("permissionPrompt", obj.get("permissionPrompt", ""))).strip()
            if len(prompt) > 300:
                warnings.append(f"permissionPrompt 超过 300 字（当前 {len(prompt)} 字），宿主将截断")
    elif runtime in {"d3", "native"}:
        d3 = obj.get("d3", {})
        if not isinstance(d3, dict):
            errors.append("d3 必须是对象")
        else:
            entry = str(d3.get("entry", "")).strip()
            if not entry or not is_safe_rel_path(entry):
                errors.append(f"d3.entry 必须为合法相对路径: {entry!r}")
            elif plugin_root.exists() and not (plugin_root / entry).exists():
                warnings.append(f"源码目录尚未编译生成 {entry}（打包分发前请先编译）")
            if "abiVersion" in d3 and d3.get("abiVersion") not in (None, ""):
                try:
                    d3_maj, d3_min = parse_d3_abi(d3.get("abiVersion"))
                    if d3_maj != host_d3_abi[0]:
                        errors.append(
                            f"d3.abiVersion 主版本不兼容：插件为 v{d3_maj}.{d3_min}，宿主支持 v{host_d3_abi[0]}.{host_d3_abi[1]}"
                        )
                    elif d3_min > host_d3_abi[1]:
                        errors.append(
                            f"d3.abiVersion 次版本高于宿主：插件需要 v{d3_maj}.{d3_min}，宿主仅支持 v{host_d3_abi[0]}.{host_d3_abi[1]}"
                        )
                except ValueError as exc:
                    errors.append(str(exc))
            prompt = str(d3.get("permissionPrompt", obj.get("permissionPrompt", ""))).strip()
            if len(prompt) > 300:
                warnings.append(f"permissionPrompt 超过 300 字（当前 {len(prompt)} 字），宿主将截断")

    return errors, warnings


def check_zip(zip_path: Path, host_abi, host_ver, host_d3_abi=(4, 0)) -> Tuple[List[str], List[str]]:
    errors: List[str] = []
    warnings: List[str] = []
    size = zip_path.stat().st_size
    if size > MAX_ZIP_BYTES:
        errors.append(f"ZIP 体积 {size} B 超过 32 MiB 上限")
        return errors, warnings

    with zipfile.ZipFile(zip_path, "r") as zf:
        infos = zf.infolist()
        if not infos:
            return ["ZIP 压缩包为空"], warnings
        if len(infos) > MAX_FILE_COUNT:
            errors.append(f"ZIP 文件数 {len(infos)} 超过 {MAX_FILE_COUNT} 上限")

        total_uncomp = 0
        manifest_bytes = None
        for info in infos:
            if info.flag_bits & 0x1:
                errors.append(f"禁止加密 ZIP 条目: {info.filename}")
            # POSIX symlink mode check
            if ((info.external_attr >> 16) & 0o170000) == 0o120000:
                errors.append(f"安全拦截：禁止符号链接: {info.filename}")
            if not info.is_dir() and not is_safe_rel_path(info.filename):
                errors.append(f"安全拦截：非法或越界路径 (Zip Slip): {info.filename}")
            total_uncomp += info.file_size
            if info.filename.endswith("plugin.json") and info.filename.count("/") <= 1:
                manifest_bytes = zf.read(info)

        if total_uncomp > MAX_EXTRACTED_BYTES:
            errors.append(f"ZIP 解压总大小 {total_uncomp} B 超过 64 MiB 上限")
        if manifest_bytes is None:
            errors.append("ZIP 根目录或单层子目录中未找到 plugin.json")
        else:
            if len(manifest_bytes) > MAX_MANIFEST_BYTES:
                errors.append("plugin.json 超过 64 KiB 上限")
            else:
                obj = json.loads(manifest_bytes.decode("utf-8"))
                e, w = check_manifest_obj(obj, Path("__zip__"), host_abi, host_ver, False, host_d3_abi)
                errors.extend(e)
                warnings.extend(w)
    return errors, warnings


def check_dir(plugin_dir: Path, host_abi, host_ver, host_d3_abi=(4, 0)) -> Tuple[List[str], List[str]]:
    manifest_path = plugin_dir / "plugin.json"
    if not manifest_path.is_file():
        return [f"缺少 plugin.json: {manifest_path}"], []
    raw = manifest_path.read_bytes()
    if len(raw) > MAX_MANIFEST_BYTES:
        return ["plugin.json 超过 64 KiB 上限"], []
    try:
        obj = json.loads(raw.decode("utf-8"))
    except Exception as exc:
        return [f"plugin.json 解析失败: {exc}"], []
    if not isinstance(obj, dict):
        return ["plugin.json 根节点必须是 JSON 对象"], []
    is_official = "official" in [p.lower() for p in plugin_dir.parts]
    return check_manifest_obj(obj, plugin_dir, host_abi, host_ver, is_official, host_d3_abi)


def main() -> int:
    parser = argparse.ArgumentParser(description="OurLand 插件清单与 ABI 兼容性校验工具")
    parser.add_argument("targets", nargs="+", help="插件目录、.zip 文件，或配合 --all 指定父目录")
    parser.add_argument("--all", action="store_true", help="递归扫描目录下所有包含 plugin.json 的子目录")
    parser.add_argument("--host-abi", default="1.0.0", help="目标宿主 ABI 版本（默认 1.0.0）")
    parser.add_argument("--host-d3-abi", default="4.0", help="目标宿主 D3 原生 ABI 版本（默认 4.0）")
    parser.add_argument("--host-version", default="1.2.2", help="目标宿主软件版本（默认 1.2.2）")
    args = parser.parse_args()

    host_abi = parse_semver(args.host_abi)
    host_d3_abi = parse_d3_abi(args.host_d3_abi)
    host_ver = parse_semver(args.host_version)

    items: List[Path] = []
    if args.all:
        for t in args.targets:
            root = Path(t)
            for mf in sorted(root.rglob("plugin.json")):
                items.append(mf.parent)
    else:
        items = [Path(t) for t in args.targets]

    total_errors = 0
    for item in items:
        if item.is_file() and item.suffix.lower() == ".zip":
            errs, warns = check_zip(item, host_abi, host_ver, host_d3_abi)
        else:
            errs, warns = check_dir(item, host_abi, host_ver, host_d3_abi)

        status = "PASS" if not errs else "FAIL"
        print(f"[{status}] {item}")
        for w in warns:
            print(f"  [WARN] {w}")
        for e in errs:
            print(f"  [ERR]  {e}")
        total_errors += len(errs)

    print(f"Checked {len(items)} target(s), {total_errors} error(s).")
    return 0 if total_errors == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
