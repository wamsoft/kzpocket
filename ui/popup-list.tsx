// 選ぶ欄 (Select) と、それに重ねて出す一覧 (PopupList)。出す場所・スクロール・キー操作は C++ の PopupList が持ち、
// ここは描くことと、押された所を伝えることだけをする
import { Index, Show } from "solid-js";
import { Text, View } from "@pocketjs/framework/solid/components";
import type { NodeMirror } from "@pocketjs/framework/native-tree";
import { type WindowBox, windowBox } from "./window-box";

/** 開いている一覧 (PopupList::StateJson)。無ければ null */
export type PopupState = {
  name: string;
  box: WindowBox;
  row: number;                  // 1 行の高さ
  bar: [number, number];        // スクロールの目印の [上, 高さ]。全部見えていれば高さは 0
  rows: { index: number; label: string; on: boolean; cursor: boolean }[];   // 見えている行だけ
} | null;

/** C++ へ送る命令 */
export type PopupCommand =
  | { type: "popup"; event: "open"; name: string; box: WindowBox }
  | { type: "popup"; event: "pick"; index: number }
  | { type: "popup"; event: "close" };

/** 押すと一覧が開く欄。label は今の値の見せる名前 */
export function Select(props: {
  name: string;
  label: string;
  send: (c: PopupCommand) => void;
  dark?: boolean;
  width?: number;               // 無ければ、入っている箱の残りいっぱい
}) {
  let frame: NodeMirror | undefined;
  return (
    <View ref={(n: NodeMirror) => { frame = n; }}
          class={props.dark
            ? "h-[28] px-2 shrink-0 gap-1 rounded-md border border-slate-500 bg-slate-800 flex-row items-center hover:bg-slate-700"
            : "h-[28] px-2 shrink-0 gap-1 rounded-md border border-slate-300 bg-white flex-row items-center hover:border-slate-400"}
          style={props.width === undefined ? { grow: 1, shrink: 1, basis: 0, minW: 0 } : { width: props.width }}
          focusable onPress={() => { if (frame) props.send({ type: "popup", event: "open", name: props.name, box: windowBox(frame) }); }}>
      <View class="flex-1 min-w-0 overflow-hidden">
        <Text class={props.dark ? "text-sm text-white" : "text-sm text-slate-900"}>{props.label}</Text>
      </View>
      <Text class={props.dark ? "text-xs text-slate-300" : "text-xs text-slate-500"}>▾</Text>
    </View>
  );
}

/** 一覧。根の箱の最後に 1 つ置く。width と height は窓の大きさ */
export function PopupList(props: {
  popup: PopupState;
  width: number; height: number;
  send: (c: PopupCommand) => void;
  dark?: boolean;
}) {
  const p = () => props.popup!;
  const rowClass = (on: boolean, cursor: boolean) => props.dark
    ? (cursor ? "px-2 shrink-0 flex-row items-center rounded-sm overflow-hidden bg-sky-700"
      : on ? "px-2 shrink-0 flex-row items-center rounded-sm overflow-hidden bg-slate-600 hover:bg-slate-700"
      : "px-2 shrink-0 flex-row items-center rounded-sm overflow-hidden hover:bg-slate-700")
    : (cursor ? "px-2 shrink-0 flex-row items-center rounded-sm overflow-hidden bg-sky-200"
      : on ? "px-2 shrink-0 flex-row items-center rounded-sm overflow-hidden bg-slate-200 hover:bg-slate-100"
      : "px-2 shrink-0 flex-row items-center rounded-sm overflow-hidden hover:bg-slate-100");
  return (
    <Show when={props.popup}>
      {/* 後ろを押せないように窓いっぱいに敷く。押したら閉じる。
          何も塗らない箱は当たりから外れて押下が後ろへ抜けるので、見えない濃さで塗る */}
      <View class="absolute left-0 top-0 bg-[#00000001]" style={{ width: props.width, height: props.height }}
            focusable onPress={() => props.send({ type: "popup", event: "close" })} />
      <View class={props.dark ? "absolute flex-col rounded-md border border-slate-500 bg-slate-800 overflow-hidden"
                              : "absolute flex-col rounded-md border border-slate-300 bg-white overflow-hidden"}
            style={{ insetL: p().box[0], insetT: p().box[1], width: p().box[2], height: p().box[3] }}>
        <View class="absolute left-[3] right-[3] top-[3] flex-col">
          <Index each={p().rows}>
            {(r) => (
              <View class={rowClass(r().on, r().cursor)} style={{ height: p().row }}
                    focusable onPress={() => props.send({ type: "popup", event: "pick", index: r().index })}>
                <Text class={props.dark ? "text-sm text-white" : "text-sm text-slate-900"}>{r().label}</Text>
              </View>
            )}
          </Index>
        </View>
        <Show when={p().bar[1] > 0}>
          <View class="absolute right-[2] w-[4] rounded-sm bg-slate-400"
                style={{ insetT: p().bar[0] + 3, height: p().bar[1] }} />
        </Show>
      </View>
    </Show>
  );
}
