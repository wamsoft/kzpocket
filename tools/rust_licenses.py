#!/usr/bin/env python3
"""
PocketJS の実行時ライブラリ（Rust。pocket_runtime を静的に繋ぐ）に入るクレートの使用許諾を 1 つのファイルにまとめる。

    python tools/rust_licenses.py <pocketjs の checkout> <SDK の sdk-manifest.json> <出力ファイル>

SDK の manifest からターゲットと features を読み、cargo metadata でその構成に入るクレートを辿る。
各クレートの名前・版・ライセンス式と、ソースに同梱の LICENSE* / COPYING* / NOTICE* の本文を書く。
cargo が要る（SDK を作るときと同じく）。
"""

import json
import os
import subprocess
import sys

LICENSE_PREFIXES = ("license", "licence", "copying", "notice", "unlicense", "copyright")


def main():
    if len(sys.argv) != 4:
        print(__doc__, file=sys.stderr)
        return 2
    src, manifest_path, out_path = sys.argv[1:]
    with open(manifest_path, encoding="utf-8") as f:
        build = json.load(f)["build"]
    triple = build["target"]
    features = build.get("features", [])
    runtime_toml = os.path.join(src, "engine", "runtime", "Cargo.toml")
    cmd = ["cargo", "metadata", "--format-version", "1", "--locked", "--manifest-path", runtime_toml,
           "--filter-platform", triple]
    if not build.get("defaultFeatures", True):
        cmd.append("--no-default-features")
    if features:
        cmd += ["--features", ",".join(features)]
    meta = json.loads(subprocess.run(cmd, check=True, capture_output=True, text=True, encoding="utf-8").stdout)

    pkgs = {p["id"]: p for p in meta["packages"]}
    nodes = {n["id"]: n for n in meta["resolve"]["nodes"]}
    root = meta["resolve"]["root"]
    members = set(meta["workspace_members"])

    # 通常の依存だけを辿る（build-dependencies / dev-dependencies は配布物に入らない）
    seen, stack = set(), [root]
    while stack:
        cur = stack.pop()
        if cur in seen:
            continue
        seen.add(cur)
        for d in nodes[cur].get("deps", []):
            if any(k.get("kind") in (None, "normal") for k in d.get("dep_kinds", [])):
                stack.append(d["pkg"])

    crates = sorted((pkgs[i] for i in seen if i not in members), key=lambda p: (p["name"], p["version"]))
    with open(out_path, "w", encoding="utf-8", newline="\n") as out:
        out.write("Rust crates linked into the PocketJS runtime (pocket_runtime)\n")
        out.write(f"target: {triple}, features: {', '.join(features) or '(none)'}\n\n")
        for p in crates:
            out.write(f"- {p['name']} {p['version']}: {p.get('license') or p.get('license_file') or '(unknown)'}\n")
        for p in crates:
            d = os.path.dirname(p["manifest_path"])
            files = sorted(n for n in os.listdir(d) if n.lower().startswith(LICENSE_PREFIXES)
                           and os.path.isfile(os.path.join(d, n)))
            out.write("\n" + "=" * 78 + f"\n{p['name']} {p['version']}  ({p.get('license') or '?'})\n")
            if p.get("repository"):
                out.write(f"{p['repository']}\n")
            out.write("=" * 78 + "\n")
            if not files:
                out.write("(no license file in the crate; see the license expression above)\n")
            for n in files:
                with open(os.path.join(d, n), encoding="utf-8", errors="replace") as f:
                    out.write(f"\n--- {n} ---\n{f.read().rstrip()}\n")
    print(f"{out_path}: {len(crates)} crates")
    return 0


if __name__ == "__main__":
    sys.exit(main())
