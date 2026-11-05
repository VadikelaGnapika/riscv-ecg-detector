#include <stdint.h>
#define UART0 ((volatile uint8_t*)0x10000000)
#define TEST_FINISHER ((volatile uint32_t*)0x100000)
#define FS 250
#ifndef SEED
#define SEED 12345
#endif
#ifndef NOISE_AMP
#define NOISE_AMP 32
#endif
#ifndef DUMP_SCEN
#define DUMP_SCEN 0
#endif

static void putc_(char c){ *UART0 = (uint8_t)c; }
static void puts_(const char *s){ while(*s) putc_(*s++); }
static void putu(uint32_t v){
    char b[11]; int i = 0;
    if(!v){ putc_('0'); return; }
    while(v){ b[i++] = '0' + v % 10; v /= 10; }
    while(i) putc_(b[--i]);
}
static void puti(int v){ if(v < 0){ putc_('-'); v = -v; } putu((uint32_t)v); }
static inline uint32_t instret(void){
    uint32_t x; __asm__ volatile("csrr %0, minstret" : "=r"(x)); return x;
}

/* ---------- Sensor model: synthetic ECG ---------- */
static uint32_t rng;
static int noise(void){
    rng = rng*1103515245u + 12345u;
    return (int)((rng >> 16) % (2*NOISE_AMP + 1)) - NOISE_AMP;
}
static int tri(int pos, int start, int w, int amp){
    int p = pos - start;
    if(p < 0 || p >= w) return 0;
    int h = w/2;
    return p <= h ? p*amp/h : (w-p)*amp/h;
}
static int ecg_sample(int n, int bpm){
    int period = (FS*60)/bpm;
    int pos = n % period;
    return tri(pos,0,10,1000) + tri(pos,period*3/10,40,200) + noise();
}

/* ---------- Filter + R-peak detection (same as main.c) ---------- */
static int sbuf[4], sidx, last_s, dump_on;
static int thr, peak_est, cur_max, in_peak, cur_idx, last_peak;
static int rr[4], rr_cnt, rr_pos;

static void det_reset(void){
    for(int i=0;i<4;i++){ sbuf[i]=0; rr[i]=0; }
    sidx=0; thr=300; peak_est=600; cur_max=0; in_peak=0;
    cur_idx=0; last_peak=-1000; rr_cnt=0; rr_pos=0; last_s=0;
}
static void process(int x, int n){
    sbuf[sidx] = x; sidx = (sidx+1) & 3;
    int s = (sbuf[0]+sbuf[1]+sbuf[2]+sbuf[3]) / 4;
    last_s = s;
    if(s > thr){
        in_peak = 1;
        if(s > cur_max){ cur_max = s; cur_idx = n; }
    } else if(in_peak){
        in_peak = 0;
        if(cur_idx - last_peak >= 50){
            if(last_peak >= 0){
                rr[rr_pos] = cur_idx - last_peak;
                rr_pos = (rr_pos+1) & 3;
                if(rr_cnt < 4) rr_cnt++;
            }
            last_peak = cur_idx;
#ifdef DUMP
            if(dump_on){ puts_("PEAK,"); putu(cur_idx); putc_('\n'); }
#endif
            peak_est = (peak_est*3 + cur_max) / 4;
            thr = peak_est / 2;
        }
        cur_max = 0;
    }
}
static int heart_rate(void){
    if(rr_cnt < 2) return 0;
    int sum = 0;
    for(int i=0;i<rr_cnt;i++) sum += rr[i];
    return (FS*60*rr_cnt) / sum;
}

typedef struct { const char *name; int bpm; int temp; } scen_t;
static const scen_t sc[] = {
    {"NORMAL",      72, 3680},
    {"TACHYCARDIA", 150, 3700},
    {"BRADYCARDIA",  40, 3650},
    {"FEVER",        72, 3950},
};

int main(void){
    uint32_t worst = 0, total = 0, count = 0;
    for(int k=0; k<4; k++){
        rng = (uint32_t)SEED + (uint32_t)k;
        det_reset();
        dump_on = (k == DUMP_SCEN);
        for(int n=0; n<10*FS; n++){
            int x = ecg_sample(n, sc[k].bpm);
            uint32_t t0 = instret();
            process(x, n);
            uint32_t cost = instret() - t0;
            if(cost > worst) worst = cost;
            total += cost; count++;
#ifdef DUMP
            if(dump_on && n < 1500){
                puts_("SAMPLE,"); puti(n); putc_(','); puti(x); putc_(',');
                puti(last_s); putc_('\n');
            }
#endif
            if(n % FS == FS-1){
                int hr = heart_rate();
                int t = sc[k].temp;
                const char *st = "OK";
                if(hr > 120) st = "WARNING:TACHYCARDIA";
                else if(hr > 0 && hr < 50) st = "WARNING:BRADYCARDIA";
                if(t > 3800) st = "WARNING:FEVER";
                puts_("RES,"); puts_(sc[k].name); putc_(',');
                putu(SEED); putc_(','); putu(NOISE_AMP); putc_(',');
                putu(n/FS+1); putc_(','); putu(hr); putc_(',');
                putu(t); putc_(','); puts_(st); putc_('\n');
            }
        }
    }
    puts_("TIMING,"); putu(SEED); putc_(','); putu(NOISE_AMP); putc_(',');
    putu(worst); putc_(','); putu(total*100/count); putc_('\n');
    *TEST_FINISHER = 0x5555;
    for(;;);
}
