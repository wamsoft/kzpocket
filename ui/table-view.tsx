// 行と列のある表。列の幅・折り返し・絞り込み・選択・スクロールは C++ の TableView が持ち、
// ここは見えている所を描くことと、押された行を伝えることだけをする。
// スクロールバーは描くだけで、つかむのは C++ が受ける (TableView::PressBar)
import { Index, Show } from "solid-js";
import { Text, View } from "@pocketjs/framework/solid/components";

/** 表の状態 (TableView::StateJson)。無ければ null */
export type TableState = {
  w: number; h: number;         // 表を出す範囲
  viewW: number; viewH: number; // 行を出す範囲
  x: number; y: number;         // columns の最初の列と rows の最初の行の、ずれ (0 以下)
  barV: [number, number];       // つまみの [端, 長さ]。全部見えていれば長さは 0
  barH: [number, number];
  filter: string;
  shown: number; total: number; // 絞り込んだあとの行の数と、全部の行の数
  progress: number;             // 縦の位置 (%)
  columns: { title: string; w: number; num: boolean; link: boolean }[];   // 見えている列だけ
  rows: { index: number; h: number; link: boolean; sel: boolean; cells: string[][] }[];  // 見えている行だけ。cells は列ごとの、折り返した行
} | null;

/** C++ へ送る命令。index は TableData::rows の番号 */
export type TableCommand = { type: "table"; event: "row"; index: number };

export type TableTheme = "light" | "sepia" | "dark";

const palettes = {
  light: { page: "#ffffff", head: "#e2e8f0", headText: "#334155", text: "#0f172a", line: "#e2e8f0", link: "#0369a1", weak: "#64748b", track: "#f1f5f9", thumb: "#94a3b8" },
  sepia: { page: "#f8f1e0", head: "#e6d9bd", headText: "#5b4a32", text: "#3b2f20", line: "#e3d6ba", link: "#8a4b12", weak: "#85745a", track: "#f0e6cf", thumb: "#b3a07c" },
  dark: { page: "#0f172a", head: "#1e293b", headText: "#cbd5e1", text: "#e2e8f0", line: "#263449", link: "#7dd3fc", weak: "#94a3b8", track: "#1e293b", thumb: "#64748b" },
};

// クラスはリテラルで書く (コンパイル時に文字列から拾われる)
function rowClass(theme: TableTheme, sel: boolean, press: boolean): string {
  if (theme === "dark") {
    return sel ? "shrink-0 flex-col bg-sky-900" : press ? "shrink-0 flex-col hover:bg-slate-800 active:bg-sky-950" : "shrink-0 flex-col";
  }
  if (theme === "sepia") {
    return sel ? "shrink-0 flex-col bg-[#ecd3a0]" : press ? "shrink-0 flex-col hover:bg-[#f2e7cd] active:bg-[#eddcb8]" : "shrink-0 flex-col";
  }
  return sel ? "shrink-0 flex-col bg-sky-200" : press ? "shrink-0 flex-col hover:bg-sky-50 active:bg-sky-100" : "shrink-0 flex-col";
}

/** 表。select を付けるとどの行も押せる。無ければ、飛べる行 (TableData::linkColumn) だけ押せる */
export function TableView(props: {
  table: TableState;
  send: (c: TableCommand) => void;
  theme?: TableTheme;
  select?: boolean;
  empty: string;                // 行が 1 つも無いときの文
  noMatch: string;              // 絞り込みで残らなかったときの文
}) {
  const t = () => props.table!;
  const theme = () => props.theme ?? "light";
  const c = () => palettes[theme()];
  const columnsW = () => t().columns.reduce((w, col) => w + col.w, 0);
  const paneW = () => (t().barV[1] > 0 ? t().viewW : t().w);   // 縦のスクロールバーが無ければ右端まで
  const rowW = () => Math.max(paneW() - t().x, columnsW());
  return (
    <Show when={props.table}>
      <View class="flex-col shrink-0 overflow-hidden" style={{ width: t().w, height: t().h, bgColor: c().page }}>
        <View class="h-[30] shrink-0 flex-row overflow-hidden" style={{ width: t().w, bgColor: c().head }}>
          <View class="flex-row shrink-0" style={{ width: rowW(), marginL: t().x }}>
            <Index each={t().columns}>
              {(col) => (
                <View class={col().num ? "h-[30] px-2 shrink-0 flex-row items-center justify-end overflow-hidden"
                                       : "h-[30] px-2 shrink-0 flex-row items-center overflow-hidden"} style={{ width: col().w }}>
                  <Text class="text-xs font-bold" style={{ textColor: c().headText }}>{col().title}</Text>
                </View>
              )}
            </Index>
          </View>
        </View>
        <View class="flex-col shrink-0 overflow-hidden" style={{ width: paneW(), height: t().viewH }}>
          <View class="flex-col shrink-0" style={{ width: rowW(), marginT: t().y, marginL: t().x }}>
            <Index each={t().rows}>
              {(r) => {
                const press = () => !!props.select || r().link;
                return (
                  <View class={rowClass(theme(), r().sel, press())} style={{ width: rowW(), height: r().h }}
                        focusable={press()} onPress={() => { if (press()) props.send({ type: "table", event: "row", index: r().index }); }}>
                    <View class="shrink-0 flex-row" style={{ width: rowW(), height: r().h - 1 }}>
                      <Index each={r().cells}>
                        {(lines, i) => (
                          <View class={t().columns[i]?.num ? "px-2 shrink-0 flex-col items-end overflow-hidden" : "px-2 shrink-0 flex-col overflow-hidden"}
                                style={{ width: t().columns[i]?.w ?? 0, paddingT: 5 }}>
                            <Index each={lines()}>
                              {(line) => (
                                <View class="h-[20] shrink-0 flex-row items-center">
                                  <Text class="text-sm" style={{ textColor: t().columns[i]?.link && r().link ? c().link : c().text }}>{line()}</Text>
                                </View>
                              )}
                            </Index>
                          </View>
                        )}
                      </Index>
                    </View>
                    <View class="h-[1] shrink-0" style={{ width: rowW(), bgColor: c().line }} />
                  </View>
                );
              }}
            </Index>
          </View>
          <Show when={t().shown === 0}>
            <View class="p-3"><Text class="text-sm" style={{ textColor: c().weak }}>{t().total === 0 ? props.empty : props.noMatch}</Text></View>
          </Show>
        </View>
        <Show when={t().barV[1] > 0}>
          <View class="absolute w-[14]" style={{ insetL: t().viewW, insetT: 30, height: t().viewH, bgColor: c().track }}>
            <View class="absolute w-[8] rounded" style={{ insetL: 3, insetT: t().barV[0], height: t().barV[1], bgColor: c().thumb }} />
          </View>
        </Show>
        <Show when={t().barH[1] > 0}>
          <View class="absolute h-[14]" style={{ insetL: 0, insetT: 30 + t().viewH, width: t().viewW, bgColor: c().track }}>
            <View class="absolute h-[8] rounded" style={{ insetT: 3, insetL: t().barH[0], width: t().barH[1], bgColor: c().thumb }} />
          </View>
        </Show>
      </View>
    </Show>
  );
}
