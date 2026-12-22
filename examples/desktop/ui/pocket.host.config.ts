import { defineHostConfig } from "@pocketjs/framework/host-config";

// 論理画面は契約の最大の大きさ。UI の根の箱を、状態で届く窓の大きさにする
export default defineHostConfig({
  host: "../host/pocket.host.json",
  app: {
    id: "jp.example.kzhello",
    title: "kzhello",
    version: "0.1.0",
    entry: "main.tsx",
    output: "kzhello",
    framework: "solid",
    viewport: { fixed: { logical: [3840, 2160], presentation: "native" } },
    features: ["text.glyphs.baked", "input.buttons", "input.pointer", "input.scroll"],
  },
});
