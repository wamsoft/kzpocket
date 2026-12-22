// 1 行の文字の欄。文字・カーソル・選択は C++ の TextFieldInput が持ち、ここは描くことと、押された所を伝えることだけをする。
// 位置はすべて C++ が同じ文字の測り方で計算した px で届く
import { Show } from "solid-js";
import { Text, View } from "@pocketjs/framework/solid/components";
import { onFrame } from "@pocketjs/framework/solid/lifecycle";
import { hitNode, nodeLayout, pointer } from "@pocketjs/framework/input";
import type { NodeMirror } from "@pocketjs/framework/native-tree";

/** 入力中の欄 (TextFieldInput::StateJson)。無ければ null */
export type FieldState = {
  name: string;
  text: string;                 // 変換中の文字を挟んだもの
  caret: number; scroll: number;
  sel: [number, number];        // 選択の [左, 幅]
  pre: [number, number];        // 変換中の文字
  clause: [number, number];     // そのうち変換の対象の文節
} | null;

/** C++ へ送る命令。x は box の左端から */
export type FieldCommand = {
  type: "field"; event: "press" | "drag" | "box"; name: string;
  x: number; box: [number, number, number, number];
};

/** 窓の中での場所 (translate は含まない) */
function windowBox(node: NodeMirror): [number, number, number, number] {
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

export function TextField(props: {
  name: string;
  value: string;                          // 入力中でないときの文字列
  field: FieldState;
  send: (c: FieldCommand) => void;
  placeholder?: string;
  width?: number;                         // 無ければ、入っている箱の残りいっぱい
}) {
  let frame: NodeMirror | undefined, inner: NodeMirror | undefined;
  let wasDown = false, dragging = false, lastX = 0, sent = "";
  const active = () => (props.field && props.field.name === props.name ? props.field : null);
  const report = (event: FieldCommand["event"], x: number, box: [number, number, number, number]) => {
    sent = box.join();
    props.send({ type: "field", event, name: props.name, x: x - box[0], box });
  };
  onFrame(() => {
    if (!frame || !inner) return;
    const p = pointer();
    const down = p !== null && (p.buttons & 1) !== 0;
    if (down && !wasDown) {
      let hit = hitNode(p!.x, p!.y);       // 上に重なった窓や、切り抜かれた所では当たらない
      while (hit && hit !== frame) hit = hit.parent;
      if (hit) {
        dragging = true;
        lastX = p!.x;
        report("press", p!.x, windowBox(inner));
      }
    } else if (down && dragging && p!.x !== lastX) {
      lastX = p!.x;
      report("drag", p!.x, windowBox(inner));
    }
    if (!down) dragging = false;
    wasDown = down;
    // 入力中は、欄が動いたら知らせる (候補の窓の場所と、横のスクロールに使う)
    if (active()) {
      const box = windowBox(inner);
      if (box.join() !== sent) report("box", box[0], box);
    } else {
      sent = "";
    }
  });
  return (
    <View ref={(n: NodeMirror) => { frame = n; }}
          class={active()
            ? "h-[28] px-2 shrink-0 rounded-md border border-sky-500 bg-white flex-row items-center"
            : "h-[28] px-2 shrink-0 rounded-md border border-slate-300 bg-white flex-row items-center hover:border-slate-400"}
          style={props.width === undefined ? { grow: 1, shrink: 1, basis: 0, minW: 0 } : { width: props.width }}>
      <View ref={(n: NodeMirror) => { inner = n; }} class="flex-1 min-w-0 h-[20] overflow-hidden">
        <Show when={active()} fallback={
          <Show when={props.value !== ""} fallback={
            <Text class="absolute left-0 top-[1] text-sm text-slate-400">{props.placeholder ?? ""}</Text>
          }>
            <Text class="absolute left-0 top-[1] text-sm text-slate-900">{props.value}</Text>
          </Show>
        }>
          <View class="absolute top-[1] h-[18] bg-sky-200"
                style={{ insetL: active()!.sel[0] - active()!.scroll, width: active()!.sel[1] }} />
          <Text class="absolute top-[1] text-sm text-slate-900" style={{ insetL: -active()!.scroll }}>{active()!.text}</Text>
          <View class="absolute top-[18] h-[1] bg-slate-500"
                style={{ insetL: active()!.pre[0] - active()!.scroll, width: active()!.pre[1] }} />
          <View class="absolute top-[18] h-[2] bg-sky-600"
                style={{ insetL: active()!.clause[0] - active()!.scroll, width: active()!.clause[1] }} />
          <View class="absolute top-[1] w-[2] h-[18] bg-slate-900" style={{ insetL: active()!.caret - active()!.scroll }} />
        </Show>
      </View>
    </View>
  );
}
