// 見本の画面。状態は C++ から {"type":"state","value":State} で丸ごと届き、操作は Command を 1 行ずつ返す。
// クラス名はコンパイル時に文字列リテラルから拾われる。つなげて作らず、全体をリテラルで書いて三項演算子で切り替える
import { createEffect, createSignal, For, onCleanup, Show } from "solid-js";
import { mount } from "@pocketjs/framework/solid";
import { Text, View } from "@pocketjs/framework/solid/components";
import { connectOverlay } from "@pocketjs/framework/overlay-host";
import { onScroll } from "@pocketjs/framework/input";

// C++ (src/main.cpp の stateJson / handleCommand) と形をそろえる
type State = {
  width: number; height: number;               // 窓の大きさ (論理 px)
  top: number; bottom: number; left: number;   // 帯の高さと左の欄の幅。C++ と同じ値を使うために届けてもらう
  count: number;
  input: string; preedit: string; focused: boolean;   // 文字の欄。文字は C++ が持つ
  items: string[];
  status: string;
};
type Command =
  | { type: "count"; delta: number }
  | { type: "open" }
  | { type: "focus" }
  | { type: "add" }
  | { type: "remove"; index: number };

const initial: State = {
  width: 960, height: 600, top: 44, bottom: 26, left: 300,
  count: 0, input: "", preedit: "", focused: false, items: [], status: "",
};
const ROW_H = 28;
const FORM_H = 52;   // 一覧の上の入力欄の高さ

function Button(props: { label: string; onPress: () => void }) {
  return (
    <View class="h-[28] px-3 shrink-0 rounded-md items-center justify-center bg-slate-700 hover:bg-slate-600 active:bg-sky-700"
          focusable onPress={props.onPress}>
      <Text class="text-sm text-white">{props.label}</Text>
    </View>
  );
}

/** 1 行の文字の欄。見た目だけを持つ (押したら focus を送り、文字は C++ から届く) */
function TextField(props: { s: () => State; onPress: () => void }) {
  const s = props.s;
  return (
    <View class={s().focused
      ? "flex-1 min-w-0 h-[28] px-2 rounded-md border border-sky-500 bg-white flex-row items-center overflow-hidden"
      : "flex-1 min-w-0 h-[28] px-2 rounded-md border border-slate-300 bg-white flex-row items-center overflow-hidden"}
          focusable onPress={props.onPress}>
      <Show when={s().input === "" && s().preedit === "" && !s().focused}>
        <Text class="text-sm text-slate-400">項目の名前</Text>
      </Show>
      <Text class="text-sm text-slate-900">{s().input}</Text>
      <Text class="text-sm text-sky-700 font-bold">{s().preedit}</Text>
      <Show when={s().focused}><View class="w-[2] h-[16] bg-slate-900" /></Show>
    </View>
  );
}

/** 一覧。スクロールの箱は無いので、切り抜いた箱の中身を marginT で上へずらす (translateY は当たりが動かない) */
function List(props: { s: () => State; send: (c: Command) => void }) {
  const s = props.s;
  const [scroll, setScroll] = createSignal(0);
  const top = () => s().top + FORM_H;
  const height = () => s().height - top() - s().bottom;
  const max = () => Math.max(0, s().items.length * ROW_H - height());
  createEffect(() => { if (scroll() > max()) setScroll(max()); });   // 項目が減ったとき・窓が伸びたとき
  onCleanup(onScroll((e) => {
    if (e.x < 0 || e.x >= s().left || e.y < top() || e.y >= top() + height()) return false;
    setScroll(Math.min(max(), Math.max(0, scroll() + e.dy)));
    return true;
  }));
  return (
    <View class="flex-1 min-h-0 flex-col overflow-hidden">
      <View class="flex-col" style={{ marginT: -scroll() }}>
        <For each={s().items}>
          {(name, i) => (
            <View class="h-[28] shrink-0 flex-row items-center px-3 gap-2 hover:bg-slate-200">
              <View class="flex-1 min-w-0 overflow-hidden"><Text class="text-sm text-slate-900">{name}</Text></View>
              <View class="w-[22] h-[22] rounded items-center justify-center hover:bg-red-200" focusable
                    onPress={() => props.send({ type: "remove", index: i() })}>
                <Text class="text-sm text-slate-600">×</Text>
              </View>
            </View>
          )}
        </For>
      </View>
    </View>
  );
}

function App() {
  const [s, setS] = createSignal<State>(initial);
  // 既定値に重ねる (C++ 側にまだ無いキーがあっても undefined にならない)
  const overlay = connectOverlay<State, Command>((v) => setS({ ...initial, ...v }));
  const send = (c: Command) => overlay.send(c);
  return (
    <View class="absolute left-0 top-0 flex-col" style={{ width: s().width, height: s().height }}>
      <View class="shrink-0 flex-row items-center gap-2 px-2 bg-slate-800" style={{ height: s().top }}>
        <Button label="開く…" onPress={() => send({ type: "open" })} />
        <View class="flex-1" />
        <Button label="−" onPress={() => send({ type: "count", delta: -1 })} />
        <View class="w-[48] items-center justify-center"><Text class="text-sm text-white">{s().count}</Text></View>
        <Button label="＋" onPress={() => send({ type: "count", delta: 1 })} />
      </View>
      <View class="flex-1 min-h-0 flex-row">
        <View class="shrink-0 flex-col bg-slate-50 overflow-hidden" style={{ width: s().left }}>
          <View class="shrink-0 flex-row items-center gap-2 px-3" style={{ height: FORM_H }}>
            <TextField s={s} onPress={() => send({ type: "focus" })} />
            <Button label="足す" onPress={() => send({ type: "add" })} />
          </View>
          <List s={s} send={send} />
        </View>
        {/* ここはアプリが描く。何も塗らない (下の絵が見え、ポインタもアプリが取る) */}
        <View class="flex-1" />
      </View>
      <View class="shrink-0 flex-row items-center px-3 bg-slate-200 overflow-hidden" style={{ height: s().bottom }}>
        <Text class="text-xs text-slate-700">{s().status}</Text>
      </View>
    </View>
  );
}

mount(() => <App />);
