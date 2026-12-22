#!/bin/sh
# アプリの UI (<app>/ui) を <app>/data/<名前>.pkb に、ホスト契約 (<app>/host/pocket.host.json) を
# <app>/host/export/pocket_profile.h にする。<名前> は ui/pocket.host.config.ts の output
#
# 使い方: tools/build_ui.sh <アプリのフォルダ> [PocketJS の checkout]   (既定は kzpocket の隣の pocketjs)
# 要るもの: bun、PocketJS の fork (https://github.com/wamsoft/pocketjs の krkrz-text-provider)
set -eu
if [ $# -lt 1 ] || [ ! -f "$1/ui/pocket.host.config.ts" ]; then
    echo "usage: build_ui.sh <app dir (has ui/pocket.host.config.ts)> [pocketjs checkout]" >&2
    exit 2
fi
kzpocket=$(cd "$(dirname "$0")/.." && pwd)
app=$(cd "$1" && pwd)
src=${2:-$kzpocket/../pocketjs}
if [ ! -f "$src/tools/pocket.ts" ]; then
    echo "PocketJS not found: $src" >&2
    exit 1
fi
pocketjs=$(cd "$src" && pwd)
ui="$app/ui"

cd "$ui"
bun install --silent
# $1 を $2 のフォルダへのリンクにする (あれば触らない)
link() {
    dst=$1
    [ -e "$dst" ] && return
    mkdir -p "$(dirname "$dst")"
    case "$(uname -s)" in
        MINGW*|MSYS*|CYGWIN*) cmd //c mklink //J "$(cygpath -w "$dst")" "$(cygpath -w "$2")" > /dev/null ;;
        *) ln -s "$2" "$dst" ;;
    esac
}
# checkout をそのまま使う (npm の版は文字計測の口を持たない)
link "$ui/node_modules/@pocketjs/framework" "$pocketjs"
# 共通の部品。import { TextField } from "@kzpocket/ui/text-field"
link "$ui/node_modules/@kzpocket/ui" "$kzpocket/ui"
# 部品の型の検査で solid-js が見つかるように (リンクの先の場所から探されるため)
link "$kzpocket/ui/node_modules/solid-js" "$pocketjs/node_modules/solid-js"
bun "$pocketjs/tools/pocket.ts" host export --config pocket.host.config.ts --out "$app/host/export"
# 前の出力 (名前を変える前のものなど) を拾わないように消してから作る
rm -f "$ui"/dist/*.pkb
# 縮めて出す (縮めないと、checkout のローカルパスがコメントで .pkb に残る)。
# "does not compile: unknown utility …" の警告が出たら、そのクラスの文字列は全体が効いていない
POCKETJS_MINIFY=1 bun "$pocketjs/tools/pocket.ts" compile --config pocket.host.config.ts
built=$(ls "$ui"/dist/*.pkb 2>/dev/null | head -n 1)
if [ -z "$built" ]; then
    echo "no .pkb produced in $ui/dist" >&2
    exit 1
fi
mkdir -p "$app/data"
cp "$built" "$app/data/"
echo "wrote $app/data/$(basename "$built")"
