#!/usr/bin/env python3
import csv, random
from pathlib import Path
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

OUT = Path.home() / "healthsoc" / "results"
rows = list(csv.DictReader(open(OUT / "results.csv")))
noises = sorted({int(r["noise"]) for r in rows})
random.seed(0)

fig, axs = plt.subplots(1, 2, figsize=(11, 4.5), sharex=True, sharey=True)
for ax, name in zip(axs, ["NORMAL", "BRADYCARDIA"]):
    means = []
    for i, n in enumerate(noises):
        errs = [float(r["err"]) for r in rows
                if r["scenario"] == name and int(r["noise"]) == n]
        ax.scatter([n + random.uniform(-4, 4) for _ in errs], errs, s=14,
                   alpha=0.5, color="tab:blue",
                   label="one seed" if i == 0 else None)
        means.append(np.nanmean(errs))
    ax.plot(noises, means, "o-", color="red", label="mean of 20 seeds")
    ax.set_title(name.capitalize())
    ax.set_xlabel("Noise amplitude (ADC counts, R wave = 1000)")
    ax.set_ylim(-0.4, 13)
    ax.grid(alpha=0.3)
axs[0].set_ylabel("Mean absolute HR error per run (bpm)")
axs[0].legend(loc="upper left")
fig.tight_layout()
fig.savefig(OUT / "fig_error_by_seed.png", dpi=200)
print("saved", OUT / "fig_error_by_seed.png")
