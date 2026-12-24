// Phân nhóm từ khóa theo cấp quyền, lấy cảm hứng từ lore Veldanava (Tensura):
//   Post-Descent  -> safe     : mã thường, không cần quyền đặc biệt
//   Pre-Descent   -> danger   : sức mạnh phải được Sanction/Incorporate cấp phép
//   True Form     -> god      : chế độ thần (Primordial_Regalia, Beginning_Eden, Genesis, @star_king)
//   Nihility      -> nihility : vùng hư vô, cắt đứt và hủy
//
// File này KHÔNG import 'vscode', nên có thể kiểm thử bằng Node (xem test/run.js).

export type Tier = "safe" | "danger" | "god" | "nihility";

export const TIER_LABEL: Record<Tier, string> = {
  safe: "Post-Descent (an toàn)",
  danger: "Pre-Descent (nguy hiểm)",
  god: "True Form (thần)",
  nihility: "Nihility Collapse (hư vô)",
};

// Từ -> cấp. Từ có tiền tố '#' hoặc '@' giữ nguyên tiền tố.
// Từ không có trong bảng này được coi là bình thường (không tô màu động).
export const TIER_WORDS: Readonly<Record<string, Tier>> = {
  "#Pre_Descent": "god",
  "#Beginning_Eden": "god",
  "@star_king": "god",
  Primordial_Regalia: "god",
  Initialize_Heaven: "god",
  Genesis: "god",
  Primordial_Actuation: "god",

  Sanction: "danger",
  Sanc_invoke: "danger",
  Sanc_genus: "danger",
  Sanc_composaggregate: "danger",
  Incorporate: "danger",
  realm: "danger",
  proclaim: "danger",
  foreign: "danger",
  sanctioned_only: "danger",
  spatial_link_core_to: "danger",
  bond: "danger",
  Existential_Archetype: "danger",
  Ontological_Dominion: "danger",

  nihility: "nihility",
  absolute_severance: "nihility",
};

export interface TierRange {
  tier: Tier;
  line: number; // 0-based
  col: number;  // 0-based
  length: number;
  text: string;
}

// Quét văn bản, trả về các từ thuộc cấp (bỏ qua comment // và chuỗi "..." / '...' / f"...").
export function scanTierRanges(text: string): TierRange[] {
  const out: TierRange[] = [];
  const lines = text.split(/\r?\n/);
  const wordRe = /[#@]?[A-Za-z_][A-Za-z0-9_]*/g;

  for (let ln = 0; ln < lines.length; ln++) {
    const src = lines[ln];
    // Đánh dấu các vị trí nằm trong chuỗi hoặc comment để bỏ qua.
    const masked = maskNonCode(src);
    wordRe.lastIndex = 0;
    let m: RegExpExecArray | null;
    while ((m = wordRe.exec(masked)) !== null) {
      const word = m[0];
      const tier = TIER_WORDS[word];
      if (tier === undefined) continue;
      // Từ đứng liền sau chữ số/chữ cái (ví dụ x1Genesis) không phải từ khóa: regex đã tách đúng theo ranh giới.
      const before = m.index > 0 ? masked[m.index - 1] : "";
      if (before !== "" && /[A-Za-z0-9_]/.test(before) && !/[#@]/.test(word[0])) continue;
      out.push({ tier, line: ln, col: m.index, length: word.length, text: word });
    }
  }
  return out;
}

// Thay ký tự trong chuỗi và comment bằng khoảng trắng (giữ nguyên độ dài để cột không lệch).
export function maskNonCode(src: string): string {
  let out = "";
  let i = 0;
  while (i < src.length) {
    const c = src[i];
    if (c === "/" && src[i + 1] === "/") {
      out += " ".repeat(src.length - i);
      break;
    }
    if (c === '"' || c === "'") {
      const q = c;
      out += " ";
      i++;
      while (i < src.length && src[i] !== q) {
        if (src[i] === "\\" && i + 1 < src.length) {
          out += "  ";
          i += 2;
        } else {
          out += " ";
          i++;
        }
      }
      if (i < src.length) {
        out += " ";
        i++;
      }
      continue;
    }
    out += c;
    i++;
  }
  return out;
}

// ---------------------------------------------------------------------------
// Mẫu màu động (dùng bởi dynamicColors.ts). Chỉ áp cho cấp god/danger/nihility.
// ---------------------------------------------------------------------------

export interface PatternSpec {
  colors: string[];   // các màu luân phiên
  perChar: boolean;   // true: mỗi ký tự một màu (rainbow chảy); false: mỗi từ một màu
  speed: number;      // số lần đổi màu mỗi giây
  glow: string[];     // các mức phát sáng (text-shadow blur); rỗng = không phát sáng
  pulse: number;      // tần số nhịp phát sáng (Hz)
}

export const PATTERNS: Readonly<Record<Exclude<Tier, "safe">, PatternSpec>> = {
  god: {
    colors: ["#FF4D6D", "#FF9F1C", "#FFE14D", "#4DFFB4", "#4DD2FF", "#7B6CFF", "#E84DFF"],
    perChar: true,
    speed: 4,
    glow: ["2px", "6px", "12px"],
    pulse: 0.8,
  },
  danger: {
    colors: ["#FF3B3B", "#FFB000"],
    perChar: false,
    speed: 1.5,
    glow: [],
    pulse: 0,
  },
  nihility: {
    colors: ["#9D4EDD", "#E0AAFF"],
    perChar: false,
    speed: 0.8,
    glow: ["3px", "9px"],
    pulse: 0.5,
  },
};

export interface PlacedSpan {
  line: number;
  col: number;
  length: number;
  colorIdx: number;
  glowIdx: number;
}

function mod(a: number, n: number): number {
  return ((a % n) + n) % n;
}

// Tính vị trí và màu của từng khoảng ở thời điểm t (giây). Hàm thuần, không phụ thuộc VS Code.
export function planFrame(ranges: readonly TierRange[], t: number, p: PatternSpec): PlacedSpan[] {
  const k = p.colors.length;
  const shift = Math.floor(t * p.speed);
  let glowIdx = 0;
  if (p.glow.length > 0) {
    const v = (Math.sin(2 * Math.PI * p.pulse * t) + 1) / 2;
    glowIdx = Math.min(p.glow.length - 1, Math.floor(v * p.glow.length));
  }
  const out: PlacedSpan[] = [];
  let charIdx = 0;
  let wordIdx = 0;
  for (const r of ranges) {
    if (p.perChar) {
      for (let c = 0; c < r.length; c++) {
        out.push({ line: r.line, col: r.col + c, length: 1, colorIdx: mod(shift + charIdx, k), glowIdx });
        charIdx++;
      }
    } else {
      out.push({ line: r.line, col: r.col, length: r.length, colorIdx: mod(shift + wordIdx, k), glowIdx });
    }
    wordIdx++;
  }
  return out;
}
