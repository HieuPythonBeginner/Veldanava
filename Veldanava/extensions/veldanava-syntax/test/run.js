// Kiểm thử parser, bảng từ khóa, grammar và màu động. Chạy: npm test (sau khi compile).
const fs = require("fs");
const path = require("path");
const assert = require("assert");

const extRoot = path.resolve(__dirname, "..");
const out = (p) => require(path.join(extRoot, "out", p));
const { parseSource, tokenize, KEYWORDS } = out("server/parser.js");
const T = out("src/tiers.js");

// Tìm thư mục gốc repo (có cả 'tests' và 'selfhost').
function findRepoRoot() {
  let d = extRoot;
  for (let i = 0; i < 8; i++) {
    if (fs.existsSync(path.join(d, "tests")) && fs.existsSync(path.join(d, "selfhost"))) return d;
    d = path.dirname(d);
  }
  return null;
}
const repo = process.env.VELDANAVA_REPO || findRepoRoot();
let passed = 0;
let failed = 0;
function check(name, fn) {
  try {
    fn();
    passed++;
    console.log("  ok   " + name);
  } catch (e) {
    failed++;
    console.log("  FAIL " + name + "\n       " + (e && e.message ? e.message.split("\n")[0] : e));
  }
}
const veld = (dir) => fs.readdirSync(dir).filter((f) => f.endsWith(".veldanava")).map((f) => path.join(dir, f));

console.log("Parser");
if (repo) {
  check("tests/positive: 0 lỗi cú pháp", () => {
    const bad = veld(path.join(repo, "tests/positive")).filter((f) => parseSource(fs.readFileSync(f, "utf8")).errors.length > 0);
    assert.deepStrictEqual(bad.map((f) => path.basename(f)), []);
  });
  check("samples/tiers.veldanava: 0 lỗi cú pháp", () => {
    const f = path.join(extRoot, "samples/tiers.veldanava");
    assert.deepStrictEqual(parseSource(fs.readFileSync(f, "utf8")).errors, []);
  });
check("selfhost/*: 0 lỗi cú pháp", () => {
    const files = fs.readdirSync(path.join(repo, "selfhost")).flatMap((d) => {
      const dir = path.join(repo, "selfhost", d);
      return fs.statSync(dir).isDirectory() ? veld(dir) : [];
    });
    assert.ok(files.length > 0);
    const bad = files.filter((f) => parseSource(fs.readFileSync(f, "utf8")).errors.some((e) => !e.warning));
    assert.deepStrictEqual(bad.map((f) => path.basename(f)), []);
  });
  check("tests/negative cú pháp: các ca bắt buộc báo lỗi", () => {
    const must = [
      "sanction_bridge_removed", "missing_primordial", "no_beginning_eden",
      "genesis_prefix_in_block", "genesis_prefix_toplevel", "verdict_branch_missing_semi",
      "fate_arm_missing_semi", "sanc_no_parens", "test_initialize_heaven_no_eden",
    ];
    for (const m of must) {
      const f = path.join(repo, "tests/negative", m + ".veldanava");
      assert.ok(parseSource(fs.readFileSync(f, "utf8")).errors.length > 0, m + " không báo lỗi");
    }
  });
  check("bảng từ khóa khớp keyword_table.h (trừ 'genesis' chữ thường)", () => {
    const hdr = fs.readFileSync(path.join(repo, "Veldanava/compiler/src/frontend/lexer/keyword_table.h"), "utf8");
    const cpp = [...hdr.matchAll(/\{"([A-Za-z_0-9]+)", TokenType/g)].map((m) => m[1]);
    assert.ok(cpp.length > 40);
    const missing = cpp.filter((k) => !KEYWORDS.has(k) && k !== "genesis");
    const extra = [...KEYWORDS].filter((k) => !cpp.includes(k));
    assert.deepStrictEqual({ missing, extra }, { missing: [], extra: [] });
  });
}
check("không treo khi gặp rác (fuzz nhỏ, deterministic)", () => {
  const alphabet = "abcXYZ_0123 \n\t:;()[]{}<>-=+*/%.,\"'#@//Genesis:verdict nextlaw otherwise establish invoke";
  let seed = 12345;
  const rnd = () => ((seed = (seed * 1103515245 + 12345) & 0x7fffffff) / 0x7fffffff);
  for (let k = 0; k < 300; k++) {
    let s = "";
    const len = 20 + Math.floor(rnd() * 300);
    for (let i = 0; i < len; i++) s += alphabet[Math.floor(rnd() * alphabet.length)];
    parseSource(s); // nếu treo, test runner sẽ bị dừng bởi timeout
  }
});
check("Genesis: thu thập từ khóa; Sanction: phân loại funcs/operators/oop", () => {
  const src = [
    "#Pre_Descent Primordial_Regalia",
    "#Beginning_Eden",
    "Genesis:",
    "    establish;",
    "    invoke;",
    ";",
    "Sanction:",
    "    Sanc_invoke f();",
    "    unification;",
    "    m<->tan();",
    ";",
    "Omniversal_Providence invoke f() -> origin_integer32:",
    "    deliverance 1;",
    ";",
    "Omniversal_Providence invoke main():",
    "    establish origin_integer32 x = f();",
    "    x += 2;",
    ";",
  ].join("\n");
  const ast = parseSource(src);
  assert.deepStrictEqual(ast.errors, []);
  assert.ok(ast.genesis_keywords.includes("establish") && ast.genesis_keywords.includes("invoke"));
  const sb = ast.statements.find((s) => s.kind === 9 || s.oop !== undefined);
  assert.ok(sb, "không có SanctionBlock");
  assert.deepStrictEqual(sb.funcs, ["f"]);
  assert.deepStrictEqual(sb.operators, ["unification"]);
  assert.deepStrictEqual(sb.oop, ["m<->tan"]);
});
check("lỗi header: '#Pre_Descent' thiếu Regalia được báo", () => {
  const ast = parseSource("#Pre_Descent\n#Beginning_Eden\n");
  assert.ok(ast.errors.some((e) => e.message.includes("Primordial_Regalia")));
});

console.log("Từ khóa và grammar");
check("TIER_WORDS khớp các scope keyword.tier.* trong tmLanguage", () => {
  const gram = JSON.parse(fs.readFileSync(path.join(extRoot, "syntaxes/veldanava.tmLanguage.json"), "utf8"));
  const byTier = { god: new Set(), danger: new Set(), nihility: new Set() };
  for (const rule of Object.values(gram.repository)) {
    for (const p of rule.patterns || []) {
      const m = /^keyword\.tier\.(god|danger|nihility)/.exec(p.name || "");
      if (!m) continue;
      // Lấy các từ trong alternation, bỏ qua \b và ký tự escape.
      const body = p.match.replace(/\\b/g, "").replace(/[()]/g, "");
      for (const w of body.split("|")) {
        if (w) byTier[m[1]].add(w);
      }
    }
  }
  const expected = { god: new Set(), danger: new Set(), nihility: new Set() };
  for (const [w, tier] of Object.entries(T.TIER_WORDS)) {
    if (tier !== "safe") expected[tier].add(w);
  }
  for (const tier of Object.keys(expected)) {
    assert.deepStrictEqual([...byTier[tier]].sort(), [...expected[tier]].sort(), "tier " + tier);
  }
});

console.log("Quét cấp và màu động");
check("scanTierRanges: bỏ qua comment và chuỗi, giữ tiền tố # và @, vị trí đúng", () => {
  const r = T.scanTierRanges('#Pre_Descent // Genesis\nx = "Genesis"; @star_king Genesis_Imperium');
  assert.deepStrictEqual(r.map((x) => x.text), ["#Pre_Descent", "@star_king"]);
  assert.deepStrictEqual([r[0].line, r[0].col, r[0].length], [0, 0, 12]);
  // Dòng 1: 'x = "Genesis"; ' có 15 ký tự trước @star_king.
  assert.deepStrictEqual([r[1].line, r[1].col, r[1].length], [1, 15, 10]);
});
check("planFrame: perChar tạo một khoảng cho mỗi ký tự, màu nằm trong bảng", () => {
  const ranges = T.scanTierRanges("Genesis Initialize_Heaven");
  const placed = T.planFrame(ranges, 0.37, T.PATTERNS.god);
  const chars = ranges.reduce((a, r) => a + r.length, 0);
  assert.strictEqual(placed.length, chars);
  for (const p of placed) {
    assert.ok(p.colorIdx >= 0 && p.colorIdx < T.PATTERNS.god.colors.length);
    assert.ok(p.glowIdx >= 0 && p.glowIdx < T.PATTERNS.god.glow.length);
  }
});
check("planFrame: màu đổi theo thời gian (rainbow chảy)", () => {
  const ranges = T.scanTierRanges("Genesis");
  const a = T.planFrame(ranges, 0.0, T.PATTERNS.god)[0].colorIdx;
  const b = T.planFrame(ranges, 0.5, T.PATTERNS.god)[0].colorIdx;
  assert.notStrictEqual(a, b);
});
check("planFrame: danger/nihility không phát sáng khi không có glow", () => {
  const ranges = T.scanTierRanges("Sanction");
  assert.strictEqual(T.planFrame(ranges, 1.3, T.PATTERNS.danger)[0].glowIdx, 0);
});

console.log(`\n${passed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
