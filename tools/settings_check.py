#!/usr/bin/env python3
"""Checks that giantsrecomp.toml.example, docs/settings.md and the code agree on every setting:

- each setting in the example file and each setting a PC Settings row changes has a row in the docs;
- the docs' Default column is the default in the setting's REXCVAR_DEFINE (src/ and the SDK);
- the docs' Settings file column holds the example file's value when it differs from that default.

    settings_check.py [repo root]      exits 1 and lists each mismatch
"""
import fnmatch
import pathlib
import re
import sys

ROOT = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path(__file__).resolve().parents[1])
# Only a call that starts its own statement: one inside an if() is a conditional default (portal_mode).
PROGRAM = re.compile(r'^\s*(?:rex::cvar::)?SetFlagAsProgramDefault\(\s*"(\w+)"\s*,\s*"([^"]*)"', re.M)
DEFINE = re.compile(r'REXCVAR_DEFINE_(\w+)\(\s*(\w+)\s*,\s*("(?:[^"\\]|\\.)*"|[^,]+?)\s*,', re.S)
# Defaults the code sets elsewhere than in REXCVAR_DEFINE.
APPLIED = {"game_data_root": '"rom"',  # giantsrecomp_app.cpp uses "rom" when the cvar is empty
           "present_cas_additional_sharpness": "0"}  # Presenter's kCasAdditionalSharpnessDefault
DOC_ROW = re.compile(r"^\|\s*`([\w*]+)`\s*\|\s*([^|]*?)\s*\|\s*([^|]*?)\s*\|", re.M)


def norm(v):
    """One spelling per value: drops backticks, a float suffix and trailing zeros."""
    v = v.strip().strip("`")
    if re.fullmatch(r"-?\d+(\.\d+)?f?", v):
        v = v.rstrip("f")
        v = v.rstrip("0").rstrip(".") if "." in v else v
    return v


def code_defaults():
    out, program = {}, {}
    for d in (ROOT / "src", ROOT / "thirdparty/rexglue-sdk/src", ROOT / "thirdparty/skylanders-portal/src"):
        for f in list(d.rglob("*.cpp")) + list(d.rglob("*.h")):
            text = f.read_text(errors="replace")
            for kind, name, value in DEFINE.findall(text):
                out.setdefault(name, (kind, norm(value)))
            program.update(PROGRAM.findall(text))
    # The app replaces some SDK defaults at startup (SetFlagAsProgramDefault).
    for name, value in program.items():
        if name in out:
            out[name] = (out[name][0], f'"{value}"' if out[name][0] == "STRING" else norm(value))
    return {k: v for k, (_, v) in out.items()}


def example_values():
    out = {}
    for line in (ROOT / "giantsrecomp.toml.example").read_text().splitlines():
        m = re.match(r"^(\w+)\s*=\s*(.*?)\s*(#.*)?$", line)
        if m:
            out[m[1]] = norm(m[2])
    return out


def menu_settings():
    text = (ROOT / "src/game_ui/options_menu.cpp").read_text()
    return set(re.findall(r'\{PageId::\w+, u"[^"]*", "(\w+)"', text))


def check():
    docs = {m[0]: (norm(m[1]), norm(m[2])) for m in DOC_ROW.findall((ROOT / "docs/settings.md").read_text())}
    code, example, errors = {**code_defaults(), **APPLIED}, example_values(), []
    for key in sorted(set(example) | menu_settings()):
        if not any(fnmatch.fnmatchcase(key, d) for d in docs):
            errors.append(f"{key}: no row in docs/settings.md")
    for key, (default, _) in sorted(docs.items()):
        if key in code and code[key] != default:
            errors.append(f"{key}: docs default {default} but the code says {code[key]}")
    for key, value in sorted(example.items()):
        if key not in docs:
            continue
        default, shipped = docs[key]
        want = "" if value == default else value
        if shipped != want:
            errors.append(f"{key}: docs Settings file column {shipped or '(empty)'} but the example file has {value}" + (", the default, so leave it empty" if not want else ""))
    return errors


if __name__ == "__main__":
    errors = check()
    print("\n".join(errors) or "ok")
    sys.exit(1 if errors else 0)
