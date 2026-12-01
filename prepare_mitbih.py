import wfdb
import numpy as np
from scipy.signal import resample_poly

RECORDS = ['100', '101', '103', '105', '108', '113', '119', '200', '208', '234']
BEAT_SYMBOLS = {'N', 'L', 'R', 'B', 'A', 'a', 'J', 'S', 'V', 'r', 'F', 'e', 'j', 'n', 'E', '/', 'f', 'Q', '?'}
DUR_SEC = 60  # 60 seconds per record -> 15,000 samples at 250 Hz

with open("mitbih_data.h", "w") as f:
    f.write("#ifndef MITBIH_DATA_H\n#define MITBIH_DATA_H\n#include <stdint.h>\n\n")
    f.write(f"#define NUM_RECORDS {len(RECORDS)}\n\n")

    for rec in RECORDS:
        print(f"Downloading and resampling record {rec}...")
        record = wfdb.rdrecord(rec, pn_dir='mitdb', sampfrom=0, sampto=360*DUR_SEC)
        ann = wfdb.rdann(rec, 'atr', pn_dir='mitdb', sampfrom=0, sampto=360*DUR_SEC)

        sig_360 = record.p_signal[:, 0]
        sig_250 = resample_poly(sig_360, 25, 36)
        sig_norm = (sig_250 - np.median(sig_250))
        scale = 1000.0 / (np.percentile(sig_norm, 99.5) - np.percentile(sig_norm, 0.5))
        sig_int = np.clip(np.round(sig_norm * scale), -2048, 2047).astype(np.int16)

        r_peaks = [int(round(s * 250.0 / 360.0)) for s, sym in zip(ann.sample, ann.symbol) if sym in BEAT_SYMBOLS]
        r_peaks = [p for p in r_peaks if 0 <= p < len(sig_int)]

        f.write(f"static const int16_t sig_{rec}[{len(sig_int)}] = {{\n  ")
        f.write(", ".join(map(str, sig_int)))
        f.write("\n};\n")

        f.write(f"static const int32_t ann_{rec}[{len(r_peaks)}] = {{\n  ")
        f.write(", ".join(map(str, r_peaks)))
        f.write("\n};\n\n")

    f.write("typedef struct { const char *id; const int16_t *sig; int len; const int32_t *ann; int n_ann; } mit_rec_t;\n")
    f.write("static const mit_rec_t mit_records[NUM_RECORDS] = {\n")
    for rec in RECORDS:
        f.write(f'  {{"{rec}", sig_{rec}, sizeof(sig_{rec})/sizeof(int16_t), ann_{rec}, sizeof(ann_{rec})/sizeof(int32_t)}},\n')
    f.write("};\n\n#endif\n")

print("Generated mitbih_data.h successfully!")
