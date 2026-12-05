#include <stdint.h>
#include "mitbih_data.h"

#define UART0 ((volatile uint8_t*)0x10000000)
#define TEST_FINISHER ((volatile uint32_t*)0x100000)
#define FS 250

static void putc_(char c){ *UART0 = (uint8_t)c; }
static void puts_(const char *s){ while(*s) putc_(*s++); }
static void putu(uint32_t v){
    char b[12]; int i = 0;
    if(!v){ putc_('0'); return; }
    while(v){ b[i++] = '0' + v % 10; v /= 10; }
    while(i) putc_(b[--i]);
}
static void put_pct(uint32_t num, uint32_t den){
    if(!den){ puts_("0.00"); return; }
    uint32_t x100 = (uint32_t)(((uint64_t)num * 10000ULL + den / 2) / den);
    putu(x100 / 100); putc_('.');
    uint32_t frac = x100 % 100;
    if(frac < 10) putc_('0');
    putu(frac);
}
static inline uint32_t instret(void){
    uint32_t x; __asm__ volatile("csrr %0, minstret" : "=r"(x)); return x;
}

/* =========================================================================
 * Detector 1: Proposed Lightweight 4-Sample Moving-Average Detector
 * ========================================================================= */
static int sbuf[4], sidx;
static int thr, peak_est, cur_max, in_peak, cur_idx, last_peak;

static void ma_reset(void){
    for(int i=0;i<4;i++) sbuf[i]=0;
    sidx=0; thr=300; peak_est=600; cur_max=0; in_peak=0;
    cur_idx=0; last_peak=-1000;
}
static int ma_process(int x, int n){
    int detected = -1;
    sbuf[sidx] = x; sidx = (sidx + 1) & 3;
    int s = (sbuf[0] + sbuf[1] + sbuf[2] + sbuf[3]) / 4;
    if(s > thr){
        in_peak = 1;
        if(s > cur_max){ cur_max = s; cur_idx = n; }
    } else if(in_peak){
        in_peak = 0;
        if(cur_idx - last_peak >= 50){
            last_peak = cur_idx;
            peak_est = (peak_est * 3 + cur_max) / 4;
            thr = peak_est / 2;
            detected = cur_idx;
        }
        cur_max = 0;
    }
    return detected;
}

/* =========================================================================
 * Detector 2: Integer Pan-Tompkins Baseline (at Fs = 250 Hz)
 * Bandpass (LP + HP) -> 5-pt Derivative -> Squaring -> 150ms MWI -> Dual Thr
 * ========================================================================= */
#define PT_MWI_LEN 38  /* ~150 ms at 250 Hz */
static int pt_x[40], pt_y1[4], pt_y2[4], pt_hp[8], pt_mwi[PT_MWI_LEN];
static int pt_idx, pt_mwi_idx;
static int64_t pt_mwi_sum;
static int64_t pt_spki, pt_npki, pt_thr1, pt_thr2;
static int pt_last_qrs, pt_cur_max, pt_cur_idx, pt_in_qrs;

static void pt_reset(void){
    for(int i=0;i<40;i++) pt_x[i]=0;
    for(int i=0;i<4;i++) pt_y1[i]=pt_y2[i]=0;
    for(int i=0;i<8;i++) pt_hp[i]=0;
    for(int i=0;i<PT_MWI_LEN;i++) pt_mwi[i]=0;
    pt_idx=0; pt_mwi_idx=0; pt_mwi_sum=0;
    pt_spki=0; pt_npki=0; pt_thr1=0; pt_thr2=0;
    pt_last_qrs=-1000; pt_cur_max=0; pt_cur_idx=0; pt_in_qrs=0;
}

static int pt_process(int sample, int n){
    int detected = -1;
    int i0 = pt_idx;
    pt_x[i0] = sample;

    /* Low-pass filter (fc ~ 11 Hz) */
    int im6  = (i0 + 40 - 6)  % 40;
    int im12 = (i0 + 40 - 12) % 40;
    int y1_0 = 2 * pt_y1[0] - pt_y1[1] + pt_x[i0] - 2 * pt_x[im6] + pt_x[im12];
    pt_y1[1] = pt_y1[0]; pt_y1[0] = y1_0;

    /* High-pass filter (fc ~ 5 Hz) */
    static int lp_hist[36], lp_idx = 0;
    if(n == 0){ for(int k=0;k<36;k++) lp_hist[k]=0; lp_idx=0; }
    lp_hist[lp_idx] = y1_0;
    int l_m16 = (lp_idx + 36 - 16) % 36;
    int l_m17 = (lp_idx + 36 - 17) % 36;
    int l_m32 = (lp_idx + 36 - 32) % 36;
    int y2_0 = pt_y2[0] - (lp_hist[lp_idx] >> 5) + lp_hist[l_m16] - lp_hist[l_m17] + (lp_hist[l_m32] >> 5);
    pt_y2[0] = y2_0;
    lp_idx = (lp_idx + 1) % 36;

    /* 5-point derivative */
    pt_hp[n & 7] = y2_0;
    int d0 = pt_hp[n & 7];
    int d1 = pt_hp[(n - 1) & 7];
    int d3 = pt_hp[(n - 3) & 7];
    int d4 = pt_hp[(n - 4) & 7];
    int der = (2 * d0 + d1 - d3 - 2 * d4) >> 3;

    /* Squaring + 38-sample (152 ms) Moving Window Integration */
    int64_t sq = (int64_t)der * (int64_t)der;
    if(sq > 0x7FFFFFFF) sq =

0x7FFFFFFF;
    pt_mwi_sum -= pt_mwi[pt_mwi_idx];
    pt_mwi[pt_mwi_idx] = (int)sq;
    pt_mwi_sum += (int)sq;
    pt_mwi_idx = (pt_mwi_idx + 1) % PT_MWI_LEN;
    int mwi = (int)(pt_mwi_sum / PT_MWI_LEN);

    pt_idx = (pt_idx + 1) % 40;

    /* Initialization during first 2 seconds (500 samples) */
    if(n < 2 * FS){
        if(mwi > pt_spki) pt_spki = mwi;
        pt_thr1 = pt_spki >> 2;
        pt_thr2 = pt_thr1 >> 1;
        return -1;
    }

    /* Adaptive dual-threshold peak detection with 200 ms refractory */
    if(mwi > pt_thr1){
        pt_in_qrs = 1;
        if(mwi > pt_cur_max){ pt_cur_max = mwi; pt_cur_idx = n; }
    } else if(pt_in_qrs){
        pt_in_qrs = 0;
        /* Compensate ~24-sample filter+MWI group delay */
        int r_est = pt_cur_idx - 42;
        if(r_est - pt_last_qrs >= 50){
            pt_last_qrs = r_est;
            pt_spki = (pt_cur_max + 7 * pt_spki) >> 3;
            pt_thr1 = pt_npki + ((pt_spki - pt_npki) >> 2);
            pt_thr2 = pt_thr1 >> 1;
            detected = r_est;
        }
        pt_cur_max = 0;
    } else if(mwi > pt_thr2){
        pt_npki = (mwi + 7 * pt_npki) >> 3;
        pt_thr1 = pt_npki + ((pt_spki - pt_npki) >> 2);
        pt_thr2 = pt_thr1 >> 1;
    }
    return detected;
}

/* =========================================================================
 * Beat-by-beat Scoring within Tolerance Window (tol_samples)
 * ========================================================================= */
static void score_beats(const int32_t *ann, int n_ann, const int32_t *det, int n_det,
                        int tol, uint32_t *tp_out, uint32_t *fp_out, uint32_t *fn_out){
    static uint8_t matched[1024];
    for(int j=0;j<n_det;j++) matched[j]=0;
    uint32_t tp = 0;
    for(int i=0;i<n_ann;i++){
        int a = ann[i];
        int best_j = -1, best_d = tol + 1;
        for(int j=0;j<n_det;j++){
            if(matched[j]) continue;
            int d = det[j] - a;
            if(d < 0) d = -d;
            if(d <= tol && d < best_d){ best_d = d; best_j = j; }
        }
        if(best_j >= 0){ matched[best_j] = 1; tp++; }
    }
    *tp_out = tp;
    *fn_out = (uint32_t)n_ann - tp;
    *fp_out = (uint32_t)n_det - tp;
}

static int32_t det_buf[1024];

int main(void){
    puts_("=== MIT-BIH Benchmark on RV32IMAC (Fs=250 Hz, 10 records x 60s) ===\n");

    for(int algo = 0; algo < 2; algo++){
        puts_(algo == 0 ? "\n--- ALGORITHM A: 4-Sample Moving Average + Adaptive Threshold ---\n"
                        : "\n--- ALGORITHM B: Integer Pan-Tompkins Baseline ---\n");
        puts_("Rec | Beats | TP_50  FP_50  FN_50 | TP_150 FP_150 FN_150 | MeanInstr/Sample\n");

        uint32_t tot_tp50=0, tot_fp50=0, tot_fn50=0;
        uint32_t tot_tp150=0, tot_fp150=0, tot_fn150=0;
        uint64_t tot_inst = 0, tot_samp = 0;

        for(int r = 0; r < NUM_RECORDS; r++){
            const mit_rec_t *rec = &mit_records[r];
            int n_det = 0;
            if(algo == 0) ma_reset(); else pt_reset();

            for(int n = 0; n < rec->len; n++){
                uint32_t t0 = instret();
                int pk = (algo == 0) ? ma_process(rec->sig[n], n) : pt_process(rec->sig[n], n);
                uint32_t dt = instret() - t0;
                tot_inst += dt;
                if(pk >= 0 && n_det < 1024) det_buf[n_det++] = pk;
            }
            tot_samp += rec->len;

            uint32_t tp50, fp50, fn50, tp150, fp150, fn150;
            score_beats(rec->ann, rec->n_ann, det_buf, n_det, 13, &tp50, &fp50, &fn50);   /* ~50 ms */
            score_beats(rec->ann, rec->n_ann, det_buf, n_det, 38, &tp150, &fp150, &fn150); /* ~150 ms */

            tot_tp50 += tp50; tot_fp50 += fp50; tot_fn50 += fn50;
            tot_tp150 += tp150; tot_fp150 += fp150; tot_fn150 += fn150;

            puts_(rec->id); puts_(" | "); putu(rec->n_ann); puts_(" | ");
            putu(tp50); puts_(" "); putu(fp50); puts_(" "); putu(fn50); puts_(" | ");
            putu(tp150); puts_(" "); putu(fp150); puts_(" "); putu(fn150); puts_(" | ");
            putu((uint32_t)(tot_inst / tot_samp)); putc_('\n');
        }

        puts_("TOTAL (50ms):  TP="); putu(tot_tp50); puts_(" FP="); putu(tot_fp50); puts_(" FN="); putu(tot_fn50);
        puts_("  Se="); put_pct(tot_tp50, tot_tp50 + tot_fn50);
        puts_("%  +P="); put_pct(tot_tp50, tot_tp50 + tot_fp50);
        puts_("%  F1="); put_pct(2 * tot_tp50, 2 * tot_tp50 + tot_fp50 + tot_fn50); puts_("%\n");

        puts_("TOTAL (150ms): TP="); putu(tot_tp150); puts_(" FP="); putu(tot_fp150); puts_(" FN="); putu(tot_fn150);
        puts_("  Se="); put_pct(tot_tp150, tot_tp150 + tot_fn150);
        puts_("%  +P="); put_pct(tot_tp150, tot_tp150 + tot_fp150);
        puts_("%  F1="); put_pct(2 * tot_tp150, 2 * tot_tp150 + tot_fp150 + tot_fn150); puts_("%\n");

        puts_("Overall Mean Instructions/Sample: "); putu((uint32_t)(tot_inst / tot_samp)); puts_("\n");
    }
    *TEST_FINISHER = 0x5555;
    for(;;);
}
