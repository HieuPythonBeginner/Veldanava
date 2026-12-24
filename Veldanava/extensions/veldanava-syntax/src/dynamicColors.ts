// Màu động cho từ khóa theo cấp (god / danger / nihility).
//
// VS Code không có màu chuyển động trong TextMate hay semantic tokens (mỗi token một màu tĩnh).
// Ở đây dùng TextEditorDecorationType: mỗi (màu × mức phát sáng) là một kiểu trang trí riêng,
// và bộ đếm thời gian đổi khoảng nào thuộc kiểu nào. Màu tĩnh trong theme vẫn là lớp nền khi tắt.

import * as vscode from "vscode";
import { PATTERNS, PatternSpec, Tier, TierRange, planFrame, scanTierRanges } from "./tiers";

const ANIMATED_TIERS: Exclude<Tier, "safe">[] = ["god", "danger", "nihility"];
const MAX_SPANS = 6000; // giới hạn số khoảng để tránh nặng máy với file rất lớn

type TypeKey = string; // `${tier}:${colorIdx}:${glowIdx}`

export class DynamicColors implements vscode.Disposable {
  private types = new Map<TypeKey, vscode.TextEditorDecorationType>();
  private timer: ReturnType<typeof setInterval> | undefined;
  private scanCache = new WeakMap<vscode.TextDocument, { version: number; ranges: TierRange[] }>();
  private lastSig = new WeakMap<vscode.TextEditor, string>();
  private subs: vscode.Disposable[] = [];

  constructor() {
    this.subs.push(
      vscode.workspace.onDidChangeConfiguration((e) => {
        if (e.affectsConfiguration("veldanava.dynamicColors")) this.restart();
      })
    );
    this.restart();
  }

  private settings(): { enabled: boolean; fps: number } {
    const cfg = vscode.workspace.getConfiguration("veldanava");
    const enabled = cfg.get<boolean>("dynamicColors.enabled", true);
    const fps = Math.min(30, Math.max(2, cfg.get<number>("dynamicColors.fps", 12)));
    return { enabled, fps };
  }

  restart(): void {
    this.stop();
    const { enabled, fps } = this.settings();
    if (!enabled) return;
    this.ensureTypes();
    this.timer = setInterval(() => this.tick(), Math.round(1000 / fps));
    this.tick();
  }

  stop(): void {
    if (this.timer !== undefined) {
      clearInterval(this.timer);
      this.timer = undefined;
    }
    for (const ed of vscode.window.visibleTextEditors) {
      for (const type of this.types.values()) ed.setDecorations(type, []);
    }
    this.lastSig = new WeakMap();
  }

  dispose(): void {
    this.stop();
    for (const type of this.types.values()) type.dispose();
    this.types.clear();
    for (const s of this.subs) s.dispose();
    this.subs = [];
  }

  private ensureTypes(): void {
    if (this.types.size > 0) return;
    for (const tier of ANIMATED_TIERS) {
      const p: PatternSpec = PATTERNS[tier];
      const glows: (string | null)[] = p.glow.length > 0 ? p.glow : [null];
      p.colors.forEach((color, c) => {
        glows.forEach((blur, g) => {
          const type = vscode.window.createTextEditorDecorationType({
            color,
            textDecoration: blur ? `none; text-shadow: 0 0 ${blur} ${color}` : undefined,
          });
          this.types.set(`${tier}:${c}:${g}`, type);
        });
      });
    }
  }

  private rangesFor(doc: vscode.TextDocument): TierRange[] {
    const cached = this.scanCache.get(doc);
    if (cached && cached.version === doc.version) return cached.ranges;
    const ranges = scanTierRanges(doc.getText());
    this.scanCache.set(doc, { version: doc.version, ranges });
    return ranges;
  }

  private tick(): void {
    const t = Date.now() / 1000;
    for (const ed of vscode.window.visibleTextEditors) {
      if (ed.document.languageId !== "veldanava") {
        // Editor đổi sang ngôn ngữ khác: xóa trang trí một lần.
        if (this.lastSig.get(ed) !== "off") {
          for (const type of this.types.values()) ed.setDecorations(type, []);
          this.lastSig.set(ed, "off");
        }
        continue;
      }
      const ranges = this.rangesFor(ed.document);

      // Chữ ký khung hình: nếu không đổi thì không gọi setDecorations lại.
      const sigParts: string[] = [String(ed.document.version)];
      const plan = new Map<TypeKey, vscode.Range[]>();
      let spans = 0;
      for (const tier of ANIMATED_TIERS) {
        const tierRanges = ranges.filter((r) => r.tier === tier);
        if (tierRanges.length === 0) continue;
        const p = PATTERNS[tier];
        const placed = planFrame(tierRanges, t, p);
        const shift = Math.floor(t * p.speed);
        const glowIdx = placed.length ? placed[0].glowIdx : 0;
        sigParts.push(`${tier}:${shift}:${glowIdx}`);
        for (const s of placed) {
          if (spans++ > MAX_SPANS) break;
          const key = `${tier}:${s.colorIdx}:${s.glowIdx}`;
          let arr = plan.get(key);
          if (!arr) {
            arr = [];
            plan.set(key, arr);
          }
          arr.push(new vscode.Range(s.line, s.col, s.line, s.col + s.length));
        }
      }
      const sig = sigParts.join("|") + `|n${ranges.length}`;
      if (this.lastSig.get(ed) === sig) continue;
      this.lastSig.set(ed, sig);

      for (const [key, type] of this.types) {
        ed.setDecorations(type, plan.get(key) ?? []);
      }
    }
  }
}
