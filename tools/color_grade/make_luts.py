#!/usr/bin/env python3
"""Writes the shipped colour grading LUTs (32^3 .cube) into data/color_grading/.

The grades work on the frontbuffer signal, before the display gamma ramp.
Run: python3 tools/color_grade/make_luts.py
"""
import os

N = 32
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "data", "color_grading")


def clamp(v):
    return min(max(v, 0.0), 1.0)


def saturate(rgb, amount):
    luma = 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2]
    return [luma + (c - luma) * amount for c in rgb]


def s_curve(c, amount):
    smooth = c * c * (3 - 2 * c)
    return c + (smooth - c) * amount


GRADES = {
    "neutral": ("Identity: no change", lambda rgb: rgb),
    "vivid": ("Vivid: more saturation and contrast",
              lambda rgb: [s_curve(clamp(c), 0.25) for c in saturate(rgb, 1.3)]),
    "warm": ("Warm: golden light",
             lambda rgb: saturate([rgb[0] * 1.06 + 0.01, rgb[1] * 1.01, rgb[2] * 0.88], 1.05)),
    "cool": ("Cool: blue daylight, teal shadows",
             lambda rgb: [rgb[0] * 0.92, rgb[1] * 0.99 + 0.01 * (1 - rgb[1]),
                          rgb[2] * 1.06 + 0.02 * (1 - rgb[2])]),
}


def main():
    os.makedirs(OUT, exist_ok=True)
    for name, (title, grade) in GRADES.items():
        lines = [f'TITLE "{title}"', f"LUT_3D_SIZE {N}", "DOMAIN_MIN 0 0 0", "DOMAIN_MAX 1 1 1"]
        for b in range(N):
            for g in range(N):
                for r in range(N):
                    rgb = grade([r / (N - 1), g / (N - 1), b / (N - 1)])
                    lines.append(" ".join(f"{clamp(c):.6f}" for c in rgb))
        with open(os.path.join(OUT, name + ".cube"), "w", newline="\n") as f:
            f.write("\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
