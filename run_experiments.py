#!/usr/bin/env python3
import subprocess, csv
from pathlib import Path
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

FW  = Path.home() / "healthsoc" / "firmware"
OUT = Path.home() / "healthsoc" / "results"
OUT.mkdir(exist_ok=True)
ELF = OUT / "exp.elf"

TRUE   = {"NORMAL": 72, "TACHYCARDIA": 150, "BRADYCARDIA": 40, "FEVER": 72}
EXPECT = {"NORMAL": "OK", "TACHYCARDIA": "WARNING:TACHYCARDIA",
          "BRADYCARDIA": "WARNING:BRADYCARDIA", "FEVER": "WARNING:FEVER"}
NOISES = [16, 64, 128, 160, 192, 224, 256]
SEEDS  = range(1, 21)

def build(seed, noise, extra=()):
    cmd = ["riscv64-unknown-elf-gcc", "-O2", "-march=rv32imac_zicsr",
           "-mabi=ilp32", "-nostdlib", "-ffreestanding",
           "-Wl,--no-warn-rwx-segments",
           f"-DSEED={seed}", f"-DNOISE_AMP={noise}", *extra,
           "-T", "link.ld", "start.S", "exp.c", "-o", str(ELF)]
    subprocess.run(cmd, cwd=FW, check=True, capture_output=True)

def run():
    r = subprocess.run(
        ["qemu-system-riscv32", "-M", "virt", "-nographic", "-monitor", "none",
         "-bios", "none", "-icount", "shift=0", "-kernel", str(ELF)],
        capture_output=True, text=True, timeout=60, stdin=subprocess.DEVNULL)
    return [l.strip() for l in r.stdout.splitlines()]

# ---------- Experiment 1: seeds x noise levels ----------
rows, timing = [], []
for noise in NOISES:
    for seed in SEEDS:
        build(seed, noise)
        per = {}
        for line in run():
            p = line.split(",")
            if p[0] == "RES":
                per.setdefault(p[1], []).append((int(p[4]), int(p[5]), p[7]))
            elif p[0] == "TIMING":
                timing.append((int(p[3]), int(p[4])))
        for name, data in per.items():
            late  = [hr for t, hr, _ in data if t >= 5]
            valid = [h for h in late if h > 0]
            err   = np.mean([abs(h - TRUE[name]) for h in valid]) if valid else np.nan
            first = next((t for t, hr, _ in data if hr > 0), np.nan)
            ok    = data[-1][2] == EXPECT[name]
            rows.append(dict(noise=noise, seed=seed, scenario=name, err=err,
                             miss=1 - len(valid)/len(late), first=first, alarm_ok=ok))
    print("finished noise level", noise)

with open(OUT / "results.csv", "w", newline="") as f:
    w = csv.DictWriter(f, fieldnames=rows[0].keys()); w.writeheader(); w.writerows(rows)

print("\nnoise  scenario      mean|err| bpm   miss%   first HR (s)   alarm ok%")
summary = {}
for noise in NOISES:
    for name in TRUE:
        sel = [r for r in rows if r["noise"] == noise and r["scenario"] == name]
        e = np.array([r["err"] for r in sel], dtype=float)
        m = float(np.nanmean(e)) if not np.all(np.isnan(e)) else float("nan")
        s = float(np.nanstd(e))  if not np.all(np.isnan(e)) else float("nan")
        summary[(noise, name)] = (m, s)
        print(f"{noise:5d}  {name:12s}  {m:6.2f} +- {s:4.2f}   "
              f"{100*np.mean([r['miss'] for r in sel]):5.1f}   "
              f"{np.nanmean([r['first'] for r in sel]):6.2f}         "
              f"{100*np.mean([r['alarm_ok'] for r in sel]):5.1f}")

wc = max(t[0] for t in timing); mean = np.mean([t[1] for t in timing]) / 100
print(f"\nInstructions per sample: worst = {wc}, mean = {mean:.1f}  ({len(timing)} runs)")

# Figure 1: error vs noise
fig, ax = plt.subplots(figsize=(8, 4.5))
width = 0.2
for i, name in enumerate(TRUE):
    m = [summary[(n, name)][0] for n in NOISES]
    s = [summary[(n, name)][1] for n in NOISES]
    ax.bar(np.arange(len(NOISES)) + i*width, m, width, yerr=s, capsize=3, label=name)
ax.set_xticks(np.arange(len(NOISES)) + 1.5*width); ax.set_xticklabels(NOISES)
ax.set_xlabel("Noise amplitude (ADC counts, R wave = 1000)")
ax.set_ylabel("Mean absolute HR error (bpm)")
ax.set_title("Heart-rate error vs noise level (20 seeds per point)")
ax.legend(); fig.tight_layout(); fig.savefig(OUT / "fig_error_vs_noise.png", dpi=200)

# ---------- Experiment 2: ECG with detected peaks ----------
fig, axs = plt.subplots(2, 1, figsize=(10, 6), sharex=True)
for ax, (k, name) in zip(axs, [(0, "NORMAL"), (2, "BRADYCARDIA")]):
    build(12345, 32, ["-DDUMP", f"-DDUMP_SCEN={k}"])
    n, raw, filt, peaks = [], [], [], []
    for line in run():
        p = line.split(",")
        if p[0] == "SAMPLE": n.append(int(p[1])); raw.append(int(p[2])); filt.append(int(p[3]))
        if p[0] == "PEAK":   peaks.append(int(p[1]))
    t = np.array(n) / 250
    ax.plot(t, raw, color="0.7", lw=0.8, label="raw ECG")
    ax.plot(t, filt, color="tab:blue", lw=1.0, label="filtered")
    for i, pk in enumerate(peaks):
        if pk < 1500: ax.axvline(pk/250, color="red", ls="--", lw=0.8,
                                 label="detected R-peak" if i == 0 else None)
    ax.set_title(f"{name} (true {TRUE[name]} bpm)"); ax.set_ylabel("ADC counts")
    ax.set_xlim(-0.2, 7.6); ax.legend(loc="upper right")
axs[1].set_xlabel("Time (s)")
fig.tight_layout(); fig.savefig(OUT / "fig_ecg_peaks.png", dpi=200)
print("\nSaved to", OUT)
