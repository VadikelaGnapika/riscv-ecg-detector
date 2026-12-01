#include <stdint.h>
#define UART0 ((volatile uint8_t*)0x10000000)
#define TEST_FINISHER ((volatile uint32_t*)0x100000)
#define FS 250                       /* sampling rate, Hz */

static void putc_(char c){ *UART0 = (uint8_t)c; }
static void puts_(const char *s){ while(*s) putc_(*s++); }
static void putu(uint32_t v){
    char b[11]; int i = 0;
    if(!v){ putc_('0'); return; }
    while(v){ b[i++] = '0' + v % 10; v /= 10; }
    while(i) putc_(b[--i]);
}
static inline uint32_t instret(void){
    uint32_t x; __asm__ volatile("csrr %0, minstret" : "=r"(x)); return x;
}

/* ---------- Sensor model: synthetic ECG (fixed point) ---------- */
static uint32_t rng = 12345u;
static int noise(void){
    rng = rng * 1103515245u + 12345u;
    return (int)((rng >> 16) & 0x3F) - 32; /* [-32, +31] ADC counts */
}
static int tri(int pos, int start, int w, int amp){
    int p = pos - start;
    if(p < 0 || p >= w) return 0;
    int h = w / 2;
    return p <= h ? p * amp / h : (w - p) * amp / h;
}
static int ecg_sample(int n, int bpm){
    int period = (FS * 60) / bpm;
    int pos = n % period;
    return tri(pos, 0, 10, 1000)               /* R wave */
         + tri(pos, period * 3 / 10, 40, 200)  /* T wave */
         + noise();
}

/* ---------- Processing: filter + R-peak detection ---------- */
static int sbuf[4], sidx;
static int thr, peak_est, cur_max, in_peak, cur_idx, last_peak;
static int rr[4], rr_cnt, rr_pos;

static void det_reset(void){
    for(int i = 0; i < 4; i++){ sbuf[i] = 0; rr[i] = 0; }
    sidx = 0; thr = 300; peak_est = 600; cur_max = 0; in_peak = 0;
    cur_idx = 0; last_peak = -1000; rr_cnt = 0; rr_pos = 0;
}
static void process(int x, int n){
    sbuf[sidx] = x; sidx = (sidx + 1) & 3;
    int s = (sbuf[0] + sbuf[1] + sbuf[2] + sbuf[3]) / 4; /* 4-sample MA */
    if(s > thr){
        in_peak = 1;
        if(s > cur_max){ cur_max = s; cur_idx = n; }
    } else if(in_peak){
        in_peak = 0;
        if(cur_idx - last_peak >= 50){                   /* 200 ms refractory */
            if(last_peak >= 0){
                rr[rr_pos] = cur_idx - last_peak;
                rr_pos = (rr_pos + 1) & 3;
                if(rr_cnt < 4) rr_cnt++;
            }
            last_peak = cur_idx;
            peak_est = (peak_est * 3 + cur_max) / 4;     /* adaptive threshold */
            thr = peak_est / 2;
        }
        cur_max = 0;
    }
}
static int heart_rate(void){
    if(rr_cnt < 2) return 0;
    int sum = 0;
    for(int i = 0; i < rr_cnt; i++) sum += rr[i];
    return (FS * 60 * rr_cnt) / sum;
}

/* ---------- Application ---------- */
typedef struct { const char *name; int bpm; int temp; } scen_t;
static const scen_t sc[] = {
    {"NORMAL",       72, 3680},
    {"TACHYCARDIA", 150, 3700},
    {"BRADYCARDIA",  40, 3650},
    {"FEVER",        72, 3950},
    {"TACHY_FEVER", 150, 3950},
};

int main(void){
    puts_("HealthSoC booting...\n");
    uint32_t worst = 0;
    uint64_t total_inst = 0;
    for(int k = 0; k < 5; k++){
        puts_("--- Scenario: "); puts_(sc[k].name);
        puts_(" (true HR="); putu(sc[k].bpm); puts_(" bpm) ---\n");
        det_reset();
        for(int n = 0; n < 10 * FS; n++){
            int x = ecg_sample(n, sc[k].bpm);
            uint32_t t0 = instret();
            process(x, n);
            uint32_t cost = instret() - t0;
            total_inst += cost;
            if(cost > worst) worst = cost;

            if(n % FS == FS - 1){                        /* once per second */
                int hr = heart_rate();
                int t = sc[k].temp;
                const char *st = "OK";
                if(hr > 0 && hr > 120) st = "WARNING:TACHYCARDIA";
                else if(hr > 0 && hr < 50) st = "WARNING:BRADYCARDIA";
                if(t > 3800) st = "WARNING:FEVER";
                puts_("t="); putu(n / FS + 1); puts_("s  HR=");
                if(hr) putu(hr); else puts_("--");
                puts_(" bpm  RR=[");
                for(int i = 0; i < rr_cnt; i++){
                    if(i) putc_(',');
                    putu(rr[i]);
                }
                puts_("]  T="); putu(t / 100); putc_('.');
                putc_('0' + (t % 100) / 10); putc_('0' + t % 10);
                puts_("  STATUS="); puts_(st);
                if(st[0] == 'W') puts_("  ALARM!");
                putc_('\n');
            }
        }
    }
    puts_("\nMax instructions per sample: "); putu(worst);
    puts_("\nTotal process() instructions (12500 samples): "); putu((uint32_t)total_inst);
    puts_("\nSimulation complete.\n");
    *TEST_FINISHER = 0x5555;
    for(;;);
}
