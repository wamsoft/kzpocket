#!/bin/sh
# UI (ui/) を data/kzhello.pkb に、ホスト契約 (host/pocket.host.json) を host/export/pocket_profile.h にする
#
# 使い方: tools/build_ui.sh [PocketJS の checkout]   (既定は kzpocket の隣の pocketjs)
# 要るもの: bun、PocketJS の fork (https://github.com/wamsoft/pocketjs の krkrz-text-provider)
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
pocketjs=$(cd "${1:-$root/../../../pocketjs}" && pwd)
ui="$root/ui"

cd "$ui"
bun install --silent
# @pocketjs/framework は checkout をそのまま使う (npm の版は文字計測の口を持たない)
fw="$ui/node_modules/@pocketjs/framework"
if [ ! -e "$fw" ]; then
    mkdir -p "$(dirname "$fw")"
    case "$(uname -s)" in
        MINGW*|MSYS*|CYGWIN*) cmd //c mklink //J "$(cygpath -w "$fw")" "$(cygpath -w "$pocketjs")" > /dev/null ;;
        *) ln -s "$pocketjs" "$fw" ;;
    esac
fi
# 縮めて出す (縮めないと、checkout のローカルパスがコメントで .pkb に残る)。
# "does not compile: unknown utility …" の警告が出たら、そのクラスの文字列は全体が効いていない
POCKETJS_MINIFY=1 bun "$pocketjs/tools/pocket.ts" compile --config pocket.host.config.ts
bun "$pocketjs/tools/pocket.ts" host export --config pocket.host.config.ts --out "$root/host/export"
mkdir -p "$root/data"
cp "$ui/dist/kzhello.pkb" "$root/data/kzhello.pkb"
echo "wrote $root/data/kzhello.pkb"
