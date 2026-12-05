import matplotlib.pyplot as plt
import matplotlib.patches as patches

plt.rcParams.update({'font.family': 'sans-serif', 'font.size': 8.5})
fig, ax = plt.subplots(figsize=(7.2, 2.2))
ax.set_xlim(0, 10)
ax.set_ylim(0, 3.2)
ax.axis('off')

ax.text(5.0, 2.95, "Bare-Metal RISC-V Signal-Processing & Validation Pipeline",
        ha='center', va='center', fontsize=10, fontweight='bold')

boxes = [
    (0.2, 1.35, 1.7, 1.1, "Input Stream\n(250 Hz)\nSynthetic ECG or\nMIT-BIH Records", "#e8f1fa", "#2b5c8f"),
    (2.2, 1.35, 1.6, 1.1, "4-Sample\nMoving Average\n(Integer Shift)", "#e8f5e9", "#2e7d32"),
    (4.1, 1.35, 1.7, 1.1, "Adaptive Thr.\n& 200-ms\nRefractory Peak", "#e8f5e9", "#2e7d32"),
    (6.1, 1.35, 1.7, 1.1, "4-Beat RR Avg.\n& Prioritized\nVital Alarms", "#fff3e0", "#ef6c00"),
    (8.1, 1.35, 1.7, 1.1, "UART0 Logs &\nminstret CSR\nProfiling", "#f3e5f5", "#6a1b9a"),
]

for x, y, w, h, label, fc, ec in boxes:
    rect = patches.FancyBboxPatch((x, y), w, h, boxstyle="round,pad=0.06,rounding_size=0.12",
                                  facecolor=fc, edgecolor=ec, linewidth=1.3)
    ax.add_patch(rect)
    ax.text(x + w/2, y + h/2, label, ha='center', va='center', fontsize=8, color='#111111')

for i in range(len(boxes) - 1):
    x1 = boxes[i][0] + boxes[i][2] + 0.06
    x2 = boxes[i+1][0] - 0.06
    y_mid = 1.9
    ax.annotate("", xy=(x2, y_mid), xytext=(x1, y_mid),
                arrowprops=dict(arrowstyle="->", lw=1.4, color="#333333"))

bottom_rect = patches.FancyBboxPatch((0.2, 0.25), 9.6, 0.72, boxstyle="round,pad=0.05,rounding_size=0.1",
                                     facecolor="#f5f5f5", edgecolor="#555555", linewidth=1.1, linestyle="--")
ax.add_patch(bottom_rect)
ax.text(5.0, 0.61, "QEMU 8.2.2 virt Validation: RV32IMAC+Zicsr  |  GCC 14.2.0 (-O0 / -O2)  |  -icount shift=0",
        ha='center', va='center', fontsize=8.3, fontweight='bold', color='#222222')

plt.tight_layout()
plt.savefig("fig1.png", dpi=300, bbox_inches="tight")
print("Generated clean fig1.png")
