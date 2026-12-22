#!/usr/bin/env python3
"""
PocketJS の C SDK を配布用に作り、作成済みの一覧 (cmake/pocket_sdk_prebuilt.json) を書く。

    python tools/package_sdk.py build <triple> --out dist [--pocketjs <checkout>] [--env 名前=値]...
    python tools/package_sdk.py list --out dist [--url <置く場所>]
    python tools/package_sdk.py name | revision

build: tools/build_sdk.cmake で作り、使用許諾を足して dist/pocket-sdk-…-<triple>.tar.gz にする。cmake・bun・cargo が要る。
list:  dist の .tar.gz の SHA-256 を並べた pocket_sdk_prebuilt.json を dist に書く。

name:  リリースの名前 (pocket-sdk-<PocketJS の版>-<加工の版>) を出す。revision: 使う PocketJS のコミットを出す。

公開するものは GitHub Actions (.github/workflows/sdk.yml) で作る。手元で作ると、ライブラリの中にユーザー名の入った
パスが残るので、build はそれを見つけたら止まる (手元で試すときは --allow-local-paths)。
"""

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RELEASES = "https://github.com/wamsoft/kzpocket/releases/download"


def pinned():
    """kzpocket が求める PocketJS の版と、作った後の加工の版"""
    with open(os.path.join(ROOT, "cmake", "PocketSdkBuild.cmake"), encoding="utf-8") as f:
        text = f.read()
    rev = re.search(r'set\(_kzp_default_rev "([0-9a-f]{40})"\)', text).group(1)
    post = re.search(r"set\(_kzp_post (\d+)\)", text).group(1)
    return rev, post


def release_name():
    rev, post = pinned()
    return f"pocket-sdk-{rev[:12]}-{post}"


def sha256(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def rust_notice(manifest, dest):
    """core / alloc など、Rust に付いている標準ライブラリの使用許諾"""
    env = dict(os.environ, RUSTUP_TOOLCHAIN=manifest["build"]["toolchain"])
    sysroot = subprocess.run(["rustc", "--print", "sysroot"], check=True, capture_output=True, text=True, env=env).stdout.strip()
    src = os.path.join(sysroot, "share", "doc", "rust", "COPYRIGHT-library.html")
    if not os.path.isfile(src):
        sys.exit(f"not found: {src}")
    shutil.copyfile(src, dest)


def local_paths(sdk):
    """SDK のファイルに残っている、この環境のホームのパス"""
    home = os.path.expanduser("~")
    needles = {home.encode(), home.replace("\\", "/").encode(), home.replace("\\", "\\\\").encode()}
    hits = []
    for base, _, names in os.walk(sdk):
        for n in names:
            with open(os.path.join(base, n), "rb") as f:
                data = f.read()
            if any(x in data for x in needles):
                hits.append(os.path.relpath(os.path.join(base, n), sdk))
    return hits


def build(args):
    os.makedirs(args.out, exist_ok=True)
    rev, post = pinned()
    with tempfile.TemporaryDirectory() as tmp:
        sdk = os.path.join(tmp, "sdk")
        cmd = ["cmake", f"-DKZPOCKET_SDK_TRIPLE={args.triple}", f"-DOUT={sdk}"]
        if args.pocketjs:
            cmd.append(f"-DPOCKETJS_DIR={os.path.abspath(args.pocketjs)}")
        if args.env:
            cmd.append("-DKZPOCKET_SDK_ENV=" + ";".join(args.env))
        subprocess.run(cmd + ["-P", os.path.join(ROOT, "tools", "build_sdk.cmake")], check=True)
        manifest_path = os.path.join(sdk, "sdk-manifest.json")
        with open(manifest_path, encoding="utf-8") as f:
            manifest = json.load(f)
        source = manifest["source"]
        if source["revision"] != rev or source["dirty"] or str(manifest.get("kzpocketPost")) != post:
            sys.exit(f"not a clean build of PocketJS {rev}: {source}, kzpocketPost {manifest.get('kzpocketPost')}")

        licenses = os.path.join(sdk, "licenses")
        os.makedirs(licenses)
        src = args.pocketjs or os.path.join(ROOT, "..", "pocketjs")
        subprocess.run([sys.executable, os.path.join(ROOT, "tools", "rust_licenses.py"), src, manifest_path,
                        os.path.join(licenses, "rust-crates.txt")], check=True)
        rust_notice(manifest, os.path.join(licenses, "rust-library.html"))

        hits = local_paths(sdk)
        if hits and not args.allow_local_paths and not os.environ.get("GITHUB_ACTIONS"):
            sys.exit("these files contain your home folder's path; publish the ones built by GitHub Actions: " + ", ".join(hits))

        archive = os.path.join(args.out, f"{release_name()}-{args.triple}.tar.gz")

        def plain(info):   # 作った人の名前や権限を入れない
            info.uid = info.gid = 0
            info.uname = info.gname = ""
            info.mode = 0o755 if info.isdir() else 0o644
            return info

        with tarfile.open(archive, "w:gz") as tar:
            for n in sorted(os.listdir(sdk)):
                tar.add(os.path.join(sdk, n), n, filter=plain)
    print(f"{archive}: {os.path.getsize(archive)} bytes, sha256 {sha256(archive)}")


def write_list(args):
    rev, _ = pinned()
    prefix = release_name() + "-"
    sdks = {}
    for n in sorted(os.listdir(args.out)):
        if n.startswith(prefix) and n.endswith(".tar.gz"):
            sdks[n[len(prefix):-len(".tar.gz")]] = {"file": n, "sha256": sha256(os.path.join(args.out, n))}
    if not sdks:
        sys.exit(f"no {prefix}*.tar.gz in {args.out}")
    out = os.path.join(args.out, "pocket_sdk_prebuilt.json")
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        json.dump({"revision": rev, "url": args.url or f"{RELEASES}/{release_name()}", "sdks": sdks}, f, indent=2)
        f.write("\n")
    print(f"{out}: {', '.join(sdks)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    p = sub.add_parser("build")
    p.add_argument("triple")
    p.add_argument("--out", required=True)
    p.add_argument("--pocketjs")
    p.add_argument("--env", action="append", default=[])
    p.add_argument("--allow-local-paths", action="store_true")
    p.set_defaults(run=build)
    p = sub.add_parser("list")
    p.add_argument("--out", required=True)
    p.add_argument("--url")
    p.set_defaults(run=write_list)
    p = sub.add_parser("name")
    p.set_defaults(run=lambda _: print(release_name()))
    p = sub.add_parser("revision")
    p.set_defaults(run=lambda _: print(pinned()[0]))
    args = parser.parse_args()
    args.run(args)


if __name__ == "__main__":
    main()
