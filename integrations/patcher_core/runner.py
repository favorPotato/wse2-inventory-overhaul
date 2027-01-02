"""Generic reversible inject/restore/status/verify runner for mod patch adapters."""

from __future__ import annotations

import argparse
import errno
import hashlib
import json
import os
import shutil
import sys
import tempfile
from dataclasses import dataclass, field
from typing import Callable, Dict, List, Optional, Sequence, Tuple, Union

from ._files import detect_newline, norm_rel_path
from .wb_asm import MODULE_INI_BEGIN, PatchContext, PatchError

BACKUP_DIRNAME = ".wse2_inv_patch_backup"
MANIFEST_FILENAME = "manifest.json"
MAIN_LUA_BEGIN_PREFIX = "-- === wse2_inv_patch begin:"
MAIN_LUA_END_PREFIX = "-- === wse2_inv_patch end:"


def _read_bytes(path: str) -> bytes:
    with open(path, "rb") as fh:
        return fh.read()


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def collect_dir_files(src_dir: str, dst_prefix: str) -> List[Tuple[str, str]]:
    """Collect `(src_abs_path, dst_rel_path)` pairs recursively under `src_dir`."""
    if not os.path.isdir(src_dir):
        raise PatchError(f"Source directory not found: {src_dir}")
    prefix = norm_rel_path(dst_prefix).rstrip("/")
    out: List[Tuple[str, str]] = []
    for root, dirs, files in os.walk(src_dir):
        dirs.sort()
        for fname in sorted(files):
            src_abs = os.path.join(root, fname)
            rel_sub = os.path.relpath(src_abs, src_dir).replace("\\", "/")
            dst_rel = f"{prefix}/{rel_sub}" if prefix else rel_sub
            out.append((src_abs, dst_rel))
    return out


def _default_core_lua_dir() -> Optional[str]:
    here = os.path.dirname(os.path.abspath(__file__))
    repo_root = os.path.abspath(os.path.join(here, "..", ".."))
    cand = os.path.join(repo_root, "lua", "wse2_inv")
    return cand if os.path.isdir(cand) else None


@dataclass
class PatchAdapter:
    """Adapter contract implemented by each module-specific patcher."""

    name: str
    patch_txt: Callable[[PatchContext], None]
    lua_files: Optional[Callable[[PatchContext], Sequence[Tuple[str, str]]]] = None
    generated_files: Optional[Callable[[PatchContext], Dict[str, Union[str, bytes]]]] = None
    verify_txt: Optional[Callable[[PatchContext], Dict[str, str]]] = None
    module_ini_config: Optional[Callable[[PatchContext], Dict[str, int]]] = None
    main_lua_block: Optional[Union[str, Callable[[PatchContext], str]]] = None
    core_lua_dir: Optional[str] = field(default_factory=_default_core_lua_dir)
    include_core_lua: bool = True


def _backup_paths(mod_dir: str) -> Tuple[str, str, str]:
    bdir = os.path.join(mod_dir, BACKUP_DIRNAME)
    manifest = os.path.join(bdir, MANIFEST_FILENAME)
    files_dir = os.path.join(bdir, "files")
    return bdir, manifest, files_dir


def _load_manifest(mod_dir: str) -> Optional[dict]:
    _, manifest_path, _ = _backup_paths(mod_dir)
    if not os.path.exists(manifest_path):
        return None
    with open(manifest_path, encoding="utf-8") as fh:
        return json.load(fh)


def _apply_managed_lua_block(existing: Optional[str], adapter_name: str, body: str) -> bytes:
    begin = f"{MAIN_LUA_BEGIN_PREFIX}{adapter_name} ==="
    end = f"{MAIN_LUA_END_PREFIX}{adapter_name} ==="
    block = f"{begin}\n{body.rstrip()}\n{end}\n"

    if existing is None:
        return block.encode("utf-8")

    newline = detect_newline(existing)
    norm_block = block.replace("\n", newline)
    b_idx = existing.find(begin)
    if b_idx != -1:
        e_idx = existing.find(end, b_idx)
        if e_idx == -1:
            raise PatchError(f"Corrupt managed block in lua/main.lua: missing end marker for {adapter_name}")
        after = e_idx + len(end)
        if existing.startswith("\r\n", after):
            after += 2
        elif existing.startswith("\n", after):
            after += 1
        updated = existing[:b_idx] + norm_block + existing[after:]
    else:
        sep = "" if (not existing or existing.endswith(("\r\n", "\n"))) else newline
        extra = newline if existing.strip() else ""
        updated = existing + sep + extra + norm_block
    return updated.encode("utf-8")


BASELINE_SUBDIRS = frozenset({"languages", "lua"})
BASELINE_ROOT_EXTS = frozenset({".txt", ".ini"})


def _build_baseline_dir(mod_dir: str, manifest: Optional[dict], tmp_dir: str) -> str:
    """Create a temp directory mirroring patch-relevant files from `mod_dir`, overlaying backed-up original bytes."""
    for entry in os.listdir(mod_dir):
        if entry == BACKUP_DIRNAME:
            continue
        src = os.path.join(mod_dir, entry)
        dst = os.path.join(tmp_dir, entry)
        if os.path.isdir(src):
            if entry.lower() in BASELINE_SUBDIRS:
                shutil.copytree(src, dst)
        else:
            if os.path.splitext(entry)[1].lower() in BASELINE_ROOT_EXTS:
                shutil.copy2(src, dst)

    if manifest is not None:
        _, _, files_dir = _backup_paths(mod_dir)
        for rel, info in manifest.get("modified_files", {}).items():
            bfile = os.path.join(files_dir, norm_rel_path(info["backup_file"]))
            if not os.path.exists(bfile):
                raise PatchError(f"Missing backup blob for {rel}: {bfile}")
            raw = _read_bytes(bfile)
            if _sha256(raw) != info["sha256_orig"]:
                raise PatchError(f"Backup checksum mismatch for {rel}")
            target = os.path.join(tmp_dir, norm_rel_path(rel))
            os.makedirs(os.path.dirname(target), exist_ok=True)
            with open(target, "wb") as fh:
                fh.write(raw)
        for rel in manifest.get("created_files", []):
            target = os.path.join(tmp_dir, norm_rel_path(rel))
            if os.path.exists(target):
                os.remove(target)
    return tmp_dir


def _collect_install_payload(adapter: PatchAdapter, ctx: PatchContext, existing_main_bytes: Optional[bytes]) -> Dict[str, bytes]:
    payload: Dict[str, bytes] = {}
    if adapter.include_core_lua and adapter.core_lua_dir:
        for src_abs, dst_rel in collect_dir_files(adapter.core_lua_dir, "lua/wse2_inv"):
            payload[norm_rel_path(dst_rel)] = _read_bytes(src_abs)

    if adapter.lua_files is not None:
        for src_abs, dst_rel in adapter.lua_files(ctx):
            norm = norm_rel_path(dst_rel)
            if not norm.startswith("lua/"):
                norm = f"lua/{norm}"
            payload[norm] = _read_bytes(src_abs)

    if adapter.generated_files is not None:
        for rel, content in adapter.generated_files(ctx).items():
            norm = norm_rel_path(rel)
            payload[norm] = content.encode("utf-8") if isinstance(content, str) else bytes(content)

    if adapter.main_lua_block is not None:
        body = adapter.main_lua_block(ctx) if callable(adapter.main_lua_block) else adapter.main_lua_block
        existing_str = existing_main_bytes.decode("utf-8") if existing_main_bytes is not None else None
        payload["lua/main.lua"] = _apply_managed_lua_block(existing_str, adapter.name, body)

    return payload


def _record_missing_parent_dirs(mod_dir: str, rel_file: str, created_dirs: set[str]) -> None:
    cur = os.path.dirname(norm_rel_path(rel_file))
    while cur:
        if os.path.isdir(os.path.join(mod_dir, cur)):
            break
        created_dirs.add(cur)
        cur = os.path.dirname(cur)


def inject(adapter: PatchAdapter, mod_dir: str, *, dry_run: bool = False) -> dict:
    """Apply `adapter` idempotently with strict validation and full-byte backup."""
    mod_dir = os.path.abspath(mod_dir)
    if not os.path.isdir(mod_dir):
        raise PatchError(f"Module directory not found: {mod_dir}")

    existing_manifest = _load_manifest(mod_dir)
    if existing_manifest is not None and existing_manifest.get("adapter") != adapter.name:
        raise PatchError(
            f"Backup already belongs to adapter '{existing_manifest.get('adapter')}', "
            f"refusing to inject '{adapter.name}'. Restore first."
        )

    with tempfile.TemporaryDirectory(prefix="wse2_inv_patch_") as tmp_dir:
        base_dir = _build_baseline_dir(mod_dir, existing_manifest, tmp_dir)
        ctx = PatchContext(base_dir, dry_run=dry_run)
        adapter.patch_txt(ctx)
        if adapter.module_ini_config is not None:
            ctx.set_module_ini_block(adapter.module_ini_config(ctx))

        main_base_path = os.path.join(base_dir, "lua", "main.lua")
        existing_main_bytes = _read_bytes(main_base_path) if os.path.exists(main_base_path) else None

        dirty_txt = ctx.dirty_files()
        install_files = _collect_install_payload(adapter, ctx, existing_main_bytes)

        all_writes: Dict[str, bytes] = {}
        for rel, data in dirty_txt.items():
            all_writes[norm_rel_path(rel)] = data
        for rel, data in install_files.items():
            all_writes[norm_rel_path(rel)] = data

        # Stage and verify all outputs in base_dir before touching target mod_dir.
        for rel, data in all_writes.items():
            target = os.path.join(base_dir, rel)
            os.makedirs(os.path.dirname(target), exist_ok=True)
            with open(target, "wb") as fh:
                fh.write(data)
        check_ctx = PatchContext(base_dir, dry_run=True)
        check_ctx.verify_all_read_only()

        summary = {
            "adapter": adapter.name,
            "mod_dir": mod_dir,
            "dry_run": dry_run,
            "replayed_from_backup": existing_manifest is not None,
            "files_written": len(all_writes),
            "stats": dict(ctx.stats),
        }
        if dry_run:
            return summary

        bdir, manifest_path, files_dir = _backup_paths(mod_dir)

        if existing_manifest is not None:
            modified_files: Dict[str, dict] = dict(existing_manifest.get("modified_files", {}))
            prev_created_files = list(existing_manifest.get("created_files", []))
            created_dirs: set[str] = set(existing_manifest.get("created_dirs", []))
        else:
            modified_files = {}
            prev_created_files = []
            created_dirs = set()

        # Pre-read originals for newly modified files before mutating mod_dir.
        pending_backups: Dict[str, bytes] = {}
        new_created_files: List[str] = []
        for norm_rel in sorted(all_writes.keys()):
            target = os.path.join(mod_dir, norm_rel)
            if norm_rel in modified_files:
                continue
            elif norm_rel in prev_created_files:
                new_created_files.append(norm_rel)
            elif os.path.exists(target):
                pending_backups[norm_rel] = _read_bytes(target)
            else:
                new_created_files.append(norm_rel)

        os.makedirs(files_dir, exist_ok=True)
        for norm_rel, orig_bytes in pending_backups.items():
            b_target = os.path.join(files_dir, norm_rel)
            os.makedirs(os.path.dirname(b_target), exist_ok=True)
            with open(b_target, "wb") as fh:
                fh.write(orig_bytes)
            modified_files[norm_rel] = {
                "backup_file": norm_rel,
                "sha256_orig": _sha256(orig_bytes),
                "size_orig": len(orig_bytes),
            }

        for norm_rel in new_created_files:
            if norm_rel not in prev_created_files:
                _record_missing_parent_dirs(mod_dir, norm_rel, created_dirs)

        for norm_rel in sorted(all_writes.keys()):
            target = os.path.join(mod_dir, norm_rel)
            os.makedirs(os.path.dirname(target), exist_ok=True)
            with open(target, "wb") as fh:
                fh.write(all_writes[norm_rel])

        # Remove stale files created by an earlier run of the same adapter only after new writes succeed.
        for old_rel in prev_created_files:
            norm_old = norm_rel_path(old_rel)
            if norm_old not in all_writes:
                old_abs = os.path.join(mod_dir, norm_old)
                if os.path.exists(old_abs):
                    os.remove(old_abs)

        # Sort deepest-first so restore can cleanly remove empty nested dirs.
        sorted_dirs = sorted(created_dirs, key=lambda d: d.count("/"), reverse=True)
        new_manifest = {
            "version": 1,
            "adapter": adapter.name,
            "modified_files": modified_files,
            "created_files": sorted(set(new_created_files)),
            "created_dirs": sorted_dirs,
            "stats": dict(ctx.stats),
        }
        with open(manifest_path, "w", encoding="utf-8") as fh:
            json.dump(new_manifest, fh, indent=2, ensure_ascii=False)

        # Read-back verification on the real module directory.
        post_ctx = PatchContext(mod_dir, dry_run=True)
        post_ctx.verify_all_read_only()

        summary["modified_files"] = len(modified_files)
        summary["created_files"] = len(new_manifest["created_files"])
        summary["created_dirs"] = len(sorted_dirs)
        return summary


def restore(mod_dir: str) -> dict:
    """Restore every modified file byte-for-byte, delete created files/dirs, and verify SHA-256."""
    mod_dir = os.path.abspath(mod_dir)
    bdir, manifest_path, files_dir = _backup_paths(mod_dir)
    manifest = _load_manifest(mod_dir)
    if manifest is None:
        raise PatchError(f"No backup found at {manifest_path}")

    # Pre-verify ALL backup blobs and SHA-256 hashes before overwriting any file in mod_dir.
    verified_blobs: List[Tuple[str, bytes, str]] = []
    for rel, info in sorted(manifest.get("modified_files", {}).items()):
        norm_rel = norm_rel_path(rel)
        b_path = os.path.join(files_dir, norm_rel_path(info["backup_file"]))
        if not os.path.isfile(b_path):
            raise PatchError(f"Backup blob missing for {norm_rel}: {b_path}")
        orig_bytes = _read_bytes(b_path)
        expected_sha = info["sha256_orig"]
        if _sha256(orig_bytes) != expected_sha:
            raise PatchError(f"Backup checksum mismatch for {norm_rel}")
        verified_blobs.append((norm_rel, orig_bytes, expected_sha))

    restored_files: List[str] = []
    for norm_rel, orig_bytes, expected_sha in verified_blobs:
        target = os.path.join(mod_dir, norm_rel)
        os.makedirs(os.path.dirname(target), exist_ok=True)
        with open(target, "wb") as fh:
            fh.write(orig_bytes)
        verify_bytes = _read_bytes(target)
        if _sha256(verify_bytes) != expected_sha:
            raise PatchError(f"Restore verification failed for {norm_rel}")
        restored_files.append(norm_rel)

    removed_files: List[str] = []
    for rel in sorted(manifest.get("created_files", [])):
        norm_rel = norm_rel_path(rel)
        target = os.path.join(mod_dir, norm_rel)
        if os.path.exists(target):
            os.remove(target)
            removed_files.append(norm_rel)

    removed_dirs: List[str] = []
    for rel_dir in sorted(manifest.get("created_dirs", []), key=lambda d: d.count("/"), reverse=True):
        norm_dir = norm_rel_path(rel_dir)
        target = os.path.join(mod_dir, norm_dir)
        if os.path.isdir(target):
            try:
                os.rmdir(target)
                removed_dirs.append(norm_dir)
            except OSError as exc:
                if exc.errno not in (errno.ENOTEMPTY, errno.EEXIST):
                    raise PatchError(f"Failed to remove directory {norm_dir}: {exc}") from exc

    shutil.rmtree(bdir)
    return {
        "adapter": manifest.get("adapter"),
        "mod_dir": mod_dir,
        "restored_files": restored_files,
        "removed_files": removed_files,
        "removed_dirs": removed_dirs,
    }


def status(mod_dir: str) -> dict:
    """Read-only patch status check for `mod_dir`."""
    mod_dir = os.path.abspath(mod_dir)
    manifest = _load_manifest(mod_dir)
    ini_path = os.path.join(mod_dir, "module.ini")
    main_lua_path = os.path.join(mod_dir, "lua", "main.lua")
    has_ini_block = False
    if os.path.exists(ini_path):
        has_ini_block = MODULE_INI_BEGIN.encode("utf-8") in _read_bytes(ini_path)
    has_lua_block = False
    if os.path.exists(main_lua_path):
        has_lua_block = MAIN_LUA_BEGIN_PREFIX.encode("utf-8") in _read_bytes(main_lua_path)
    return {
        "mod_dir": mod_dir,
        "backup_present": manifest is not None,
        "adapter": manifest.get("adapter") if manifest else None,
        "modified_files": len(manifest.get("modified_files", {})) if manifest else 0,
        "created_files": len(manifest.get("created_files", [])) if manifest else 0,
        "created_dirs": len(manifest.get("created_dirs", [])) if manifest else 0,
        "module_ini_block": has_ini_block,
        "main_lua_block": has_lua_block,
    }


def verify(adapter: PatchAdapter, mod_dir: str) -> dict:
    """Read-only roundtrip and fingerprint verification without modifying any file."""
    mod_dir = os.path.abspath(mod_dir)
    ctx = PatchContext(mod_dir, dry_run=True)
    file_results = ctx.verify_all_read_only()
    adapter_results: Dict[str, str] = {}
    if adapter.verify_txt is not None:
        adapter_results = adapter.verify_txt(ctx)
    return {
        "adapter": adapter.name,
        "mod_dir": mod_dir,
        "symbols": {
            "troops": len(ctx.syms.troops),
            "items": len(ctx.syms.items),
            "scripts": len(ctx.syms.scripts),
            "strings": len(ctx.syms.strings),
            "quick_strings": len(ctx.syms.quick_strings),
            "variables": len(ctx.syms.variables),
            "parties": len(ctx.syms.parties),
            "skills": len(ctx.syms.skills),
        },
        "files": file_results,
        "adapter_checks": adapter_results,
    }


def run_cli(adapter: PatchAdapter, argv: Optional[List[str]] = None) -> int:
    """Standard CLI entrypoint reusable by any module patch adapter."""
    parser = argparse.ArgumentParser(
        prog=f"wse2_inv_patch[{adapter.name}]",
        description=f"Reversible wse2-inventory-overhaul patcher for {adapter.name}.",
    )
    sub = parser.add_subparsers(dest="command", required=True)

    p_inj = sub.add_parser("inject", help="Install or idempotently re-apply patch.")
    p_inj.add_argument("--dry-run", action="store_true", help="Validate without modifying files.")
    p_inj.add_argument("mod_dir")

    p_res = sub.add_parser("restore", help="Restore backed-up files byte-for-byte and remove created files.")
    p_res.add_argument("mod_dir")

    p_st = sub.add_parser("status", help="Show read-only patch status.")
    p_st.add_argument("mod_dir")

    p_ver = sub.add_parser("verify", help="Run read-only roundtrip and adapter fingerprint checks.")
    p_ver.add_argument("mod_dir")

    args = parser.parse_args(argv)
    try:
        if args.command == "inject":
            res = inject(adapter, args.mod_dir, dry_run=args.dry_run)
            print(json.dumps(res, indent=2, ensure_ascii=False))
        elif args.command == "restore":
            res = restore(args.mod_dir)
            print(json.dumps(res, indent=2, ensure_ascii=False))
        elif args.command == "status":
            res = status(args.mod_dir)
            print(json.dumps(res, indent=2, ensure_ascii=False))
        elif args.command == "verify":
            res = verify(adapter, args.mod_dir)
            print(json.dumps(res, indent=2, ensure_ascii=False))
        return 0
    except (PatchError, json.JSONDecodeError, UnicodeDecodeError, OSError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
