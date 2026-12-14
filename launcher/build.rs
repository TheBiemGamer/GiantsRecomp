// Generates the launcher's settings list from the game's own sources, so the two never drift:
// the rows and choices from src/game_ui/settings_table.h, the table name, default and help text
// from each cvar's REXCVAR_DEFINE_* line.

use regex_lite::Regex;
use std::collections::HashMap;
use std::fmt::Write as _;
use std::path::{Path, PathBuf};

fn main() {
    let repo = Path::new(env!("CARGO_MANIFEST_DIR")).parent().unwrap().to_path_buf();
    let table_path = repo.join("src/game_ui/settings_table.h");
    let hash_path = repo.join("docs/game/default.xex.sha256");
    println!("cargo:rerun-if-changed={}", table_path.display());
    println!("cargo:rerun-if-changed={}", hash_path.display());
    println!("cargo:rerun-if-changed=toolchain.toml");

    let hash = std::fs::read_to_string(&hash_path).expect("docs/game/default.xex.sha256");
    let hash: String = hash.chars().take_while(|c| c.is_ascii_hexdigit()).collect();
    assert_eq!(hash.len(), 64, "default.xex.sha256 must start with 64 hex characters");
    println!("cargo:rustc-env=GIANTSRECOMP_XEX_SHA256={hash}");

    let table = std::fs::read_to_string(&table_path).expect("settings_table.h");
    let cvars = cvar_definitions(&repo);
    let out = generate(&table, &cvars);
    let dest = PathBuf::from(std::env::var("OUT_DIR").unwrap()).join("settings_gen.rs");
    std::fs::write(dest, out).unwrap();

}

struct CvarDef {
    category: String,
    default: String,
}

fn unescape(s: &str) -> String {
    let mut out = String::new();
    let mut chars = s.chars().peekable();
    while let Some(c) = chars.next() {
        if c != '\\' {
            out.push(c);
            continue;
        }
        match chars.next() {
            Some('u') => {
                let hex: String = (0..4).filter_map(|_| chars.next()).collect();
                out.push(char::from_u32(u32::from_str_radix(&hex, 16).unwrap()).unwrap());
            }
            Some('n') => out.push('\n'),
            Some(o) => out.push(o),
            None => {}
        }
    }
    out
}

fn cvar_definitions(repo: &Path) -> HashMap<String, CvarDef> {
    let re = Regex::new(
        r#"REXCVAR_DEFINE_\w+\(\s*([\w#]+)\s*,\s*("(?:[^"\\]|\\.)*"|#\w+|[^,]+?)\s*,\s*"([^"]*)"[\s\\]*,[\s\\]*((?:"(?:[^"\\]|\\.)*"[\s\\]*)+)"#,
    )
    .unwrap();
    let mut out = HashMap::new();
    let mut files = vec![];
    for dir in ["src", "thirdparty/rexglue-sdk/src", "thirdparty/skylanders-portal/src"] {
        collect(&repo.join(dir), &mut files);
    }
    for f in files {
        let Ok(text) = std::fs::read_to_string(&f) else { continue };
        if !text.contains("REXCVAR_DEFINE_") {
            continue;
        }
        for c in re.captures_iter(&text) {
            let name = c[1].to_string();
            let default = c[2].trim().to_string();
            let def = CvarDef { category: c[3].to_string(), default };
            // The controller-button cvars come from one macro: pad_bind_##button with default #button.
            if let Some(stem) = name.strip_suffix("##button") {
                for b in ["a", "b", "x", "y", "lb", "rb", "back", "start", "ls", "rs", "up", "down", "left", "right"] {
                    out.insert(
                        format!("{stem}{b}"),
                        CvarDef { category: def.category.clone(), default: b.to_string() },
                    );
                }
                continue;
            }
            out.insert(name, def);
        }
    }
    out
}

fn collect(dir: &Path, out: &mut Vec<PathBuf>) {
    let Ok(rd) = std::fs::read_dir(dir) else { return };
    for e in rd.flatten() {
        let p = e.path();
        if p.is_dir() {
            if !p.ends_with("thirdparty") {
                collect(&p, out);
            }
        } else if matches!(p.extension().and_then(|e| e.to_str()), Some("cpp" | "h" | "inc")) {
            out.push(p);
        }
    }
}

fn rust_str(s: &str) -> String {
    format!("{s:?}")
}

fn generate(table: &str, cvars: &HashMap<String, CvarDef>) -> String {
    // The game's Settings tiles; the launcher shows one page per tile, titled after the enum name.
    let enum_re = Regex::new(r"enum class Group\s*\{([^}]*)\}").unwrap();
    let page_ids: Vec<String> =
        enum_re.captures(table).expect("Group enum")[1].split(',').map(|s| s.trim().to_string()).filter(|s| !s.is_empty()).collect();
    let page_text: Vec<String> = page_ids.iter().map(|id| id.trim_start_matches('k').to_string()).collect();
    let layout_re = Regex::new(r#"kButtonLayout\s*=\s*"(\w+)""#).unwrap();
    let layout_key = layout_re.captures(table).expect("kButtonLayout")[1].to_string();

    let choice_re = Regex::new(r"Choice\s+(k\w+)\[\]\s*=\s*\{((?:[^;])*?)\};").unwrap();
    let pair_re = Regex::new(r#"\{\s*u"((?:[^"\\]|\\.)*)"\s*,\s*"((?:[^"\\]|\\.)*)"\s*\}"#).unwrap();
    let mut choices: HashMap<String, Vec<(String, String)>> = HashMap::new();
    for c in choice_re.captures_iter(table) {
        let list: Vec<_> = pair_re.captures_iter(&c[2]).map(|p| (unescape(&p[1]), unescape(&p[2]))).collect();
        assert!(!list.is_empty(), "choice list {} is empty", &c[1]);
        choices.insert(c[1].to_string(), list);
    }

    let row_re = Regex::new(r#"\{\s*Group::(k\w+)\s*,\s*u"((?:[^"\\]|\\.)*)"\s*,\s*("\w+"|kButtonLayout)\s*,\s*(k\w+)\s*,\s*(true|false)\s*\}"#).unwrap();
    let settings_block = table.split("kSettings[]").nth(1).expect("kSettings");
    let mut out = String::new();
    writeln!(out, "pub const PAGES: &[(&str, &str)] = &[").unwrap();
    for (id, text) in page_ids.iter().zip(&page_text) {
        writeln!(out, "    ({}, {}),", rust_str(id), rust_str(text)).unwrap();
    }
    writeln!(out, "];\npub const SETTINGS: &[SettingDef] = &[").unwrap();
    let mut rows = 0;
    for r in row_re.captures_iter(settings_block) {
        // The button layout row stands for the pad_bind_* cvars; it takes their table in the file.
        let layout = &r[3] == "kButtonLayout";
        let cvar = if layout { layout_key.as_str() } else { r[3].trim_matches('"') };
        let pad = CvarDef { category: cvars.get("pad_bind_a").expect("pad_bind_a").category.clone(), default: "\"standard\"".into() };
        let def = if layout { &pad } else { cvars.get(cvar).unwrap_or_else(|| panic!("no REXCVAR_DEFINE_* found for setting {cvar}")) };
        let list = choices.get(&r[4]).unwrap_or_else(|| panic!("no choice list {}", &r[4]));
        let label = unescape(&r[2]);
        let default = def.default.trim_matches('"').to_string();
        write!(
            out,
            "    SettingDef {{ page: {}, label: {}, cvar: {}, category: {}, default: {}, string_value: {}, choices: &[",
            rust_str(&r[1]),
            rust_str(&label),
            rust_str(cvar),
            rust_str(&def.category),
            rust_str(&default),
            def.default.starts_with('"'),
        )
        .unwrap();
        for (t, v) in list {
            write!(out, "Choice {{ text: {}, value: {} }}, ", rust_str(t), rust_str(v)).unwrap();
        }
        writeln!(out, "] }},").unwrap();
        rows += 1;
    }
    writeln!(out, "];").unwrap();
    assert!(rows >= 10, "found only {rows} settings in settings_table.h; did its format change?");
    let declared = settings_block.matches("Group::").count();
    assert_eq!(rows, declared, "parsed {rows} of {declared} settings rows in settings_table.h");
    out
}
