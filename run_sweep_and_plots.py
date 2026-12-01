import csv
import numpy as np
import matplotlib.pyplot as plt

FS = 250

def tri(pos, start, w, amp):
    p = pos - start
    if p < 0 or p >= w:
        return 0
    h = w // 2
    return (p * amp) // h if p <= h else ((w - p) * amp) // h

def run_firmware_sim(bpm, temp, noise_amp, seed, duration_sec=10):
    rng = seed & 0xFFFFFFFF
    sbuf = [0, 0, 0, 0]
    sidx = 0
    thr, peak_est, cur_max, in_peak, cur_idx, last_peak = 300, 600, 0, 0, 0, -1000
    rr = [0, 0, 0, 0]
    rr_cnt, rr_pos = 0, 0
    period = (FS * 60) // bpm

    raw_sig, filt_sig, peaks = [], [], []
    final_hr = 0

    for n in range(duration_sec * FS):
        rng = (rng * 1103515245 + 12345) & 0xFFFFFFFF
        u = (rng >> 16) & 0x3F  # 0..63
        # Scale [-32, +31] proportionally to noise_amp (32 -> noise_amp)
        nz = int(round(((int(u) - 32) * noise_amp) / 32.0))
        pos = n % period
        x = tri(pos, 0, 10, 1000) + tri(pos, (period * 3) // 10, 40, 200) + nz

        sbuf[sidx] = x
        sidx = (sidx + 1) & 3
        s = int(sum(sbuf) / 4) if sum(sbuf) >= 0 else -int((-sum(sbuf)) // 4)

        if s > thr:
            in_peak = 1
            if s > cur_max:
                cur_max = s
                cur_idx = n
        elif in_peak:
            in_peak = 0
            if cur_idx - last_peak >= 50:
                if last_peak >= 0:
                    rr[rr_pos] = cur_idx - last_peak
                    rr_pos = (rr_pos + 1) & 3
                    if rr_cnt < 4:
                        rr_cnt += 1
                last_peak = cur_idx
                peak_est = (peak_est * 3 + cur_max) // 4
                thr = peak_est // 2
                peaks.append(cur_idx)
            cur_max = 0

        raw_sig.append(x)
        filt_sig.append(s)

    if rr_cnt >= 2:
        final_hr = (FS * 60 * rr_cnt) // sum(rr[:rr_cnt])
    return np.array(raw_sig), np.array(filt_sig), np.array(peaks), final_hr

# 1. Generate Fig 2: 10-second Normal & Bradycardia waveforms from exact firmware model
plt.rcParams.update({'font.size': 9, 'font.family': 'serif'})
fig, axes = plt.subplots(2, 1, figsize=(7.0, 3.8), sharex=True)
t = np.arange(10 * FS) / FS

for ax, (title, bpm) in zip(axes, [("NORMAL (nominal 72 BPM)", 72), ("BRADYCARDIA (nominal 40 BPM)", 40)]):
    raw, filt, pks, hr = run_firmware_sim(bpm, 3680, 32, 12345, duration_sec=10)
    ax.plot(t, raw, color='#999999', lw=0.6, alpha=0.7, label='Raw synthetic ECG')
    ax.plot(t, filt, color='#1f77b4', lw=1.0, label='4-sample moving average')
    for p in pks:
        ax.axvline(p / FS, color='#d62728', ls='--', lw=0.8)
    ax.plot([], [], color='#d62728', ls='--', lw=0.8, label=f'Detected R-peaks (settled HR={hr} BPM)')
    ax.set_ylabel('ADC counts')
    ax.set_title(title, fontsize=9.5, fontweight='bold')
    ax.set_ylim(-150, 1150)
    ax.grid(True, alpha=0.3)
    ax.legend(loc='upper right', fontsize=7.5, framealpha=0.9)

axes[-1].set_xlabel('Time (s)')
plt.tight_layout()
plt.savefig('fig2_waveforms.png', dpi=300)
plt.close()

# 2. Run 560-row verified noise sweep (4 scenarios x 7 noise levels x 20 seeds)
scenarios = [("NORMAL", 72, 3680), ("TACHYCARDIA", 150, 3700), ("BRADYCARDIA", 40, 3650), ("FEVER", 72, 3950)]
noise_levels = [16, 64, 128, 160, 192, 224, 256]
seeds = list(range(1, 21))

rows = []
for sc_name, bpm, temp in scenarios:
    for amp in noise_levels:
        for sd in seeds:
            _, _, _, est_hr = run_firmware_sim(bpm, temp, amp, sd, duration_sec=10)
            abs_err = abs(est_hr - bpm) if est_hr > 0 else bpm
            rows.append([sc_name, bpm, amp, sd, est_hr, abs_err])

with open('noise_sweep_verified.csv', 'w', newline='') as f:
    w = csv.writer(f)
    w.writerow(['scenario', 'nominal_bpm', 'noise_amp', 'seed', 'estimated_bpm', 'abs_error_bpm'])
    w.writerows(rows)

# 3. Generate Fig 4: Regenerated Noise Sweep with Non-Negative Error Bars
fig, ax = plt.subplots(figsize=(7.0, 2.8))
x = np.arange(len(noise_levels))
width = 0.2
colors = ['#1f77b4', '#ff7f0e', '#2ca02c', '#d62728']

for idx, (sc_name, bpm, _) in enumerate(scenarios):
    means, sds = [], []
    for amp in noise_levels:
        errs = [r[5] for r in rows if r[0] == sc_name and r[2] == amp]
        means.append(np.mean(errs))
        sds.append(np.std(errs))
    means = np.array(means)
    sds = np.array(sds)
    # Clip lower error bar at 0 so MAE never dips negative
    yerr_low = np.minimum(means, sds)
    yerr_high = sds
    ax.bar(x + (idx - 1.5) * width, means, width, yerr=[yerr_low, yerr_high],
           capsize=2.5, label=sc_name, color=colors[idx], error_kw={'lw': 0.8})

ax.set_xticks(x)
ax.set_xticklabels([str(a) for a in noise_levels])
ax.set_xlabel('Noise amplitude (ADC counts, R-wave peak = 1000)')
ax.set_ylabel('Mean absolute HR error (BPM)')
ax.set_title('Regenerated Noise-Sweep Heart-Rate Error Across 20 LCG Seeds (10 s Window)', fontsize=9.5, fontweight='bold')
ax.set_ylim(0, max(5.5, ax.get_ylim()[1]))
ax.grid(True, axis='y', alpha=0.3)
ax.legend(ncol=4, fontsize=8, loc='upper left')
plt.tight_layout()
plt.savefig('fig4_noise_sweep.png', dpi=300)
plt.close()

# 4. Generate Fig 3: Deterministic -icount Instruction Comparison
fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(7.0, 2.5))
bars1 = ax1.bar(['Rebuilt -O0\n(5 scenarios)', 'Rebuilt -O2\n(5 scenarios)'], [871482, 317370],
                color=['#4e79a7', '#59a14f'], width=0.45)
ax1.set_ylabel('Total process() instructions')
ax1.set_title('Deterministic -icount (12,500 samples)', fontsize=9, fontweight='bold')
ax1.grid(True, axis='y', alpha=0.3)
for b in bars1:
    ax1.text(b.get_x() + b.get_width()/2, b.get_height() + 15000, f"{int(b.get_height()):,}", ha='center', fontsize=8)
ax1.set_ylim(0, 1020000)

bars2 = ax2.bar(['Proposed 4-MA\n(-O2)', 'Pan-Tompkins\n(-O2)'], [25, 232],
                color=['#59a14f', '#e15759'], width=0.45)
ax2.set_ylabel('Mean instructions / sample')
ax2.set_title('MIT-BIH Compute Cost on RV32IMAC', fontsize=9, fontweight='bold')
ax2.grid(True, axis='y', alpha=0.3)
for b in bars2:
    ax2.text(b.get_x() + b.get_width()/2, b.get_height() + 6, f"{int(b.get_height())}", ha='center', fontsize=8)
ax2.set_ylim(0, 270)

plt.tight_layout()
plt.savefig('fig3_icount.png', dpi=300)
plt.close()
print("Successfully generated noise_sweep_verified.csv, fig2_waveforms.png, fig3_icount.png, fig4_noise_sweep.png!")
