#!/usr/bin/env python3
"""Generate firmware/obi-wan/patches.generated.h from patches/ob-x-bank.json.

The JSON bank is the single source of truth: parameter order, display groups,
defaults and every patch's sparse overrides.  No external dependencies.

    python tools/make_patches.py
"""

import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BANK = ROOT / "patches" / "ob-x-bank.json"
OUT = ROOT / "firmware" / "obi-wan" / "patches.generated.h"
OUT_EDITOR = ROOT / "firmware" / "obi-wan" / "editor" / "patches.generated.js"

MIN_MAX = {
    "osc1_wave": (0, 3), "osc2_wave": (0, 3), "unison": (1, 3),
    "sync": (0, 1), "crossmod": (0, 1), "vcf_type": (0, 1), "vcf_slope": (0, 1),
    "lfo_wave": (0, 3), "lfo_dest": (0, 3), "fx_sat_type": (0, 2),
    "fx_wah_mode": (0, 2), "fx_delay_type": (0, 2), "fx_reverb_type": (0, 3),
    "osc1_coarse": (-24, 24), "osc2_coarse": (-24, 24),
    "osc1_fine": (-50, 50), "osc2_fine": (-50, 50),
    "bend_range": (0, 12),
}
STEPS = {"osc1_wave": 4, "osc2_wave": 4, "unison": 3, "sync": 2, "crossmod": 2,
         "vcf_type": 2, "vcf_slope": 2, "lfo_wave": 4, "lfo_dest": 4,
         "fx_sat_type": 3, "fx_wah_mode": 3, "fx_delay_type": 3,
         "fx_reverb_type": 4, "osc1_coarse": 49, "osc2_coarse": 49,
         "osc1_fine": 101, "osc2_fine": 101, "bend_range": 13}
LABELS = {
    "osc1_wave": "OSC1 WAVE", "osc1_coarse": "OSC1 COARSE", "osc1_fine": "OSC1 FINE",
    "osc2_wave": "OSC2 WAVE", "osc2_coarse": "OSC2 COARSE", "osc2_fine": "OSC2 FINE",
    "osc_mix": "OSC MIX", "detune": "DETUNE", "unison": "UNISON", "sync": "SYNC",
    "crossmod": "XMOD", "noise": "NOISE", "vcf_cutoff": "CUTOFF", "vcf_reso": "RES",
    "vcf_env": "VCF ENV", "vcf_keytrack": "KEY TRACK", "vcf_type": "VCF MODE",
    "vcf_slope": "VCF SLOPE", "amp_attack": "AMP A", "amp_decay": "AMP D",
    "amp_sustain": "AMP S", "amp_release": "AMP R", "env_attack": "ENV A",
    "env_decay": "ENV D", "env_sustain": "ENV S", "env_release": "ENV R",
    "lfo_wave": "LFO WAVE", "lfo_rate": "LFO RATE", "lfo_depth": "LFO DEPTH",
    "lfo_dest": "LFO DEST", "glide": "GLIDE", "bend_range": "BEND",
    "vel_amp": "VEL AMP", "vel_vcf": "VEL VCF", "vibrato": "VIBRATO",
    "spread": "SPREAD", "fx_sat_type": "SAT TYPE", "fx_drive": "DRIVE",
    "fx_comp": "COMP", "fx_eq_low": "EQ LOW", "fx_eq_mid": "EQ MID",
    "fx_eq_high": "EQ HIGH", "fx_wah_mode": "WAH MODE", "fx_wah_speed": "WAH RATE",
    "fx_wah_depth": "WAH DEPTH", "fx_wah_res": "WAH RES", "fx_wah_mix": "WAH MIX",
    "fx_chorus": "CHORUS", "fx_chorus_rate": "CHORUS RATE",
    "fx_chorus_depth": "CHORUS DEP", "fx_phaser": "PHASER",
    "fx_phaser_rate": "PHASER RATE", "fx_trem_depth": "TREM DEPTH",
    "fx_trem_rate": "TREM RATE", "fx_pan_depth": "PAN DEPTH",
    "fx_rotary_on": "ROTARY", "fx_rotary_speed": "ROT SPEED",
    "fx_rotary_depth": "ROT DEPTH", "fx_delay_type": "ECHO TYPE",
    "fx_delay_mix": "ECHO MIX", "fx_delay_ms": "ECHO TIME", "fx_delay_fb": "ECHO FB",
    "fx_reverb_type": "VERB TYPE", "fx_reverb_mix": "VERB MIX",
    "fx_reverb_decay": "VERB DECAY", "fx_crush": "CRUSH", "fx_tone": "TONE",
    "fx_master": "MASTER",
}
CHOICES = {
    "osc1_wave": ["SAW", "TRI", "PULSE", "SQR"],
    "osc2_wave": ["SAW", "TRI", "PULSE", "SQR"],
    "vcf_type": ["LP", "HP/BP"], "vcf_slope": ["2P", "4P"],
    "lfo_wave": ["SIN", "TRI", "SQR", "S&H"],
    "lfo_dest": ["VCF", "VCA", "PITCH", "PAN"],
    "fx_sat_type": ["OFF", "SOLID", "TUBE"],
    "fx_wah_mode": ["OFF", "AUTO", "ENV"],
    "fx_delay_type": ["OFF", "TAPE", "PING"],
    "fx_reverb_type": ["OFF", "ROOM", "HALL", "PLATE"],
}


def cstr(s: str) -> str:
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def main() -> int:
    bank = json.loads(BANK.read_text(encoding="utf-8"))
    order = bank["order"]
    defaults = bank["defaults"]
    patches = bank["patches"]
    assert len(order) == 68, len(order)
    assert len(patches) == 80, len(patches)
    missing = set(order) - set(defaults)
    if missing:
        raise SystemExit(f"defaults missing: {sorted(missing)}")
    for i, p in enumerate(patches):
        unknown = set(p["values"]) - set(order)
        if unknown:
            raise SystemExit(f"patch {i} unknown params: {sorted(unknown)}")
        if len(p["name"]) > 16:
            raise SystemExit(f"patch {i} name too long: {p['name']}")

    lines = [
        "/* GENERATED FILE -- do not edit.  Run `python tools/make_patches.py`. */",
        f"/* Source: patches/ob-x-bank.json -- {len(patches)} original OBI-WAN patches + FX scenes. */",
        "#ifndef OB_PATCHES_GENERATED_H", "#define OB_PATCHES_GENERATED_H", "",
        '#include "vibe.h"', "",
        "enum {",
    ]
    for i, key in enumerate(order):
        lines.append(f"  P_{key.upper()} = {i},")
    lines += [f"  P_COUNT = {len(order)},",
              f"  OB_PATCH_COUNT = {len(patches)},",
              "  OB_BANK_SLOTS = 16,",
              f"  OB_BANK_PAGES = {(len(patches) + 15) // 16}",
              "};", ""]

    for key, vals in CHOICES.items():
        lines.append(f"static const char *const OB_CHOICES_{key.upper()}[] = "
                     "{" + ", ".join(cstr(v) for v in vals) + "};")
    lines.append("")

    lines.append("static const vibe_param OBI_WAN_PARAMS[P_COUNT] = {")
    for key in order:
        lo, hi = MIN_MAX.get(key, (0.0, 1.0))
        lo_f = f"{lo}.0f" if isinstance(lo, int) else f"{lo}f"
        hi_f = f"{hi}.0f" if isinstance(hi, int) else f"{hi}f"
        def_f = f"{float(defaults[key]):.6f}f"
        steps = STEPS.get(key, 0)
        choices = f"OB_CHOICES_{key.upper()}" if key in CHOICES else "0"
        lines.append(f'  {{"{key}", {cstr(LABELS.get(key, key.upper()))}, {lo_f}, {hi_f}, {def_f}, "", {steps}, {choices}}},')
    lines.append("};")
    lines.append("")

    # Host Editor groups: one label per parameter, in parameter order.
    group_labels = [""] * len(order)
    for tab, (name, keys) in zip(["A", "B", "C", "D", "E"], bank["groups"]):
        gname = {"OSC": "OSCILLATORS", "VCF": "FILTER", "ENV": "ENVELOPES",
                 "LFO": "LFO / MOD", "FX": "FX RACK"}[name]
        for key in keys:
            group_labels[order.index(key)] = f"{tab} · {gname}"
    lines.append("static const char *const OBI_WAN_GROUPS[P_COUNT] = {")
    lines.append("  " + ", ".join(cstr(s) for s in group_labels))
    lines.append("};")
    lines.append("")

    lines.append("static const float OB_DEFAULTS[P_COUNT] = {")
    lines.append("  " + ", ".join(f"{float(defaults[k]):.6f}f" for k in order))
    lines.append("};")
    lines.append("")
    lines.append("static const char *const OB_PATCH_NAMES[OB_PATCH_COUNT] = {")
    for p in patches:
        lines.append("  " + cstr(p["name"]) + ",")
    lines.append("};")
    lines.append("")
    lines.append("static const char *const OB_PATCH_CATS[OB_PATCH_COUNT] = {")
    for p in patches:
        lines.append("  " + cstr(p["cat"]) + ",")
    lines.append("};")
    lines.append("")
    lines.append("static const float OB_PATCH_VALUES[OB_PATCH_COUNT][P_COUNT] = {")

    def fmt(v: float) -> str:
        n = int(v)
        if float(n) == v:
            return f"{n}.0f"
        return f"{v:.6f}f"

    for p in patches:
        values = [fmt(defaults[k]) for k in order]
        for k, v in p["values"].items():
            values[order.index(k)] = fmt(float(v))
        lines.append("  { " + ", ".join(values) + " },")
    lines.append("};")
    lines.append("")
    lines.append("#endif /* OB_PATCHES_GENERATED_H */")

    OUT.write_text("\n".join(lines) + "\n", encoding="utf-8")

    # The custom Editor page keeps its own patch list: hosts may cap the number
    # of parameter-menu choices, but every patch must stay reachable there.
    js = [
        "/* GENERATED FILE -- do not edit.  Run `python tools/make_patches.py`. */",
        f"/* Source: patches/ob-x-bank.json -- {len(patches)} patches. */",
        "window.OBI_WAN_PATCHES = [",
    ]
    for p in patches:
        js.append(f"  {{ \"name\": {json.dumps(p['name'])}, \"cat\": {json.dumps(p['cat'])} }},")
    js += ["];", ""]
    OUT_EDITOR.parent.mkdir(parents=True, exist_ok=True)
    OUT_EDITOR.write_text("\n".join(js), encoding="utf-8")

    print(f"wrote {OUT.relative_to(ROOT)} ({len(order)} params, {len(patches)} patches)")
    print(f"wrote {OUT_EDITOR.relative_to(ROOT)} ({len(patches)} editor patches)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
