// 部品が C++ へ知らせる、箱の場所
import { nodeLayout } from "@pocketjs/framework/input";
import type { NodeMirror } from "@pocketjs/framework/native-tree";

/** [左, 上, 幅, 高さ]。論理 px */
export type WindowBox = [number, number, number, number];

/** 窓の中での場所 (translate は含まない) */
export function windowBox(node: NodeMirror): WindowBox {
  let x = 0, y = 0, w = 0, h = 0;
  for (let n: NodeMirror | null = node; n; n = n.parent) {
    const r = nodeLayout(n);
    if (!r) continue;
    if (n === node) { w = r.w; h = r.h; }
    x += r.x;
    y += r.y;
  }
  return [x, y, w, h];
}
