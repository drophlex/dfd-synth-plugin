// Dark Funk Durcal Synt — effects: three-head tape echo, reverb, beat-repeat stutter, master section.
#pragma once
#include "Common.h"

namespace dfd {

struct FxParams {
    int heads = 7;            // bitmask H1 H2 H3 (0 = plain digital delay)
    float echoTime = 0.375f;  // in beats (1 = quarter)
    float echoFb = 0.45f, echoWow = 0.3f, echoMix = 0.35f;
    float revSize = 0.6f, revDamp = 0.5f, revMix = 0.25f;
    float crushBits = 0, crushRate = 0;
    float filter = 0;         // -1 low-pass ... 0 open ... +1 high-pass (DJ filter macro)
    float drive = 0.0f, master = 0.8f;    // (DRIVE was 0.15 by default: it bent the whole mix at the factory settings)
};

struct TapeEcho {
    std::vector<float> bufL, bufR; int w = 0, n = 0; float sr = 48000;
    float wowPh = 0, fltPh = 0; OnePole lpL, lpR, hpL, hpR;
    void prepare(float s) { sr = s; n = 1; while (n < (int)(s * 6)) n <<= 1; bufL.assign(n, 0); bufR.assign(n, 0); w = 0; }
    float read(const std::vector<float>& b, float d) const {
        float pos = (float)w - d; while (pos < 0) pos += n;
        int i = (int)pos; float t = pos - i;
        return b[i & (n - 1)] + (b[(i + 1) & (n - 1)] - b[i & (n - 1)]) * t;
    }
    void process(float inL, float inR, float& outL, float& outR, const FxParams& p, float bpm) {
        float beat = 60.0f / std::max(bpm, 30.0f) * sr;
        float base = clampf(p.echoTime * beat, 64.0f, n / 3.2f);
        int heads = p.heads <= 0 ? 1 : p.heads;
        wowPh += 0.55f / sr; if (wowPh > 1) wowPh -= 1;
        fltPh += 5.8f / sr; if (fltPh > 1) fltPh -= 1;
        float mod = (std::sin(kTwoPi * wowPh) * 18.0f + std::sin(kTwoPi * fltPh) * 2.5f) * (p.heads > 0 ? p.echoWow : 0.0f);
        float sl = 0, sr2 = 0; int nh = 0;
        for (int h = 0; h < 3; ++h) if (heads >> h & 1) {
            float d = base * (h + 1) + mod * (h + 1);
            sl += read(bufL, d); sr2 += read(bufR, d * (p.heads > 0 ? 1.0f : 1.0f)); ++nh;
        }
        float norm = nh == 1 ? 1.0f : nh == 2 ? 0.7071f : 0.577f;
        float yl = sl * norm, yr = sr2 * norm;
        float fbl = sl / nh, fbr = sr2 / nh;
        lpL.set(3500.0f - p.echoWow * 1800.0f, sr); lpR.set(3500.0f - p.echoWow * 1800.0f, sr);
        hpL.set(p.heads > 0 ? 140.0f : 40.0f, sr); hpR.set(p.heads > 0 ? 140.0f : 40.0f, sr);
        fbl = hpL.hp(lpL.lp(fbl)); fbr = hpR.hp(lpR.lp(fbr));
        float fb = clampf(p.echoFb, 0.0f, 0.95f);
        // Dec 2026: the tape's saturation used to bend everything written to the echo, even at the factory settings (a
        // waveshaper on the whole echo bus). The write is now exactly linear under -4.4 dBFS and only bends above it
        // (so pushed repeats still saturate and never run away), and the tape's colour blends in with TAPE WOW from 30 %
        // (full at 70 %, where it is the old curve).
        const float sat = p.heads > 0 ? 1.0f + p.echoWow * 2.0f : 1.0f;
        const float colour = p.heads > 0 ? clampf((p.echoWow - 0.3f) * 2.5f, 0.0f, 1.0f) : 0.0f;
        bufL[w] = tape(inL + fbr * fb, sat, colour);   // ping-pong-ish cross feed
        bufR[w] = tape(inR + fbl * fb, sat, colour);
        w = (w + 1) & (n - 1);
        outL = yl; outR = yr;
    }
    // linear up to the knee (0.6), then a smooth bend to a ±1 ceiling; plus the tape's colour (the old curve), blended
    static float tape(float x, float sat, float colour) {
        const float a = std::fabs(x), k = 0.6f;
        const float clean = a <= k ? x : std::copysign(k + (1.0f - k) * softclip((a - k) / (1.0f - k)), x);
        return colour > 0.0f ? clean + (softclip(x * sat) / sat - clean) * colour : clean;
    }
};

struct Reverb {  // 4-line FDN with Householder mixing; cheap and smooth
    std::vector<float> d[4]; int len[4] = {0}, w[4] = {0}; float lp[4] = {0}; float sr = 48000;
    std::vector<float> ap[2]; int apLen[2] = {0}, apW[2] = {0};
    void prepare(float s) {
        sr = s; static const float L[4] = {0.0297f, 0.0371f, 0.0411f, 0.0437f};
        for (int i = 0; i < 4; ++i) { len[i] = (int)(L[i] * s * 1.6f); d[i].assign(len[i] + 1, 0); w[i] = 0; lp[i] = 0; }
        static const float A[2] = {0.0051f, 0.0127f};
        for (int i = 0; i < 2; ++i) { apLen[i] = (int)(A[i] * s); ap[i].assign(apLen[i] + 1, 0); apW[i] = 0; }
    }
    void process(float inL, float inR, float& outL, float& outR, const FxParams& p) {
        float x = (inL + inR) * 0.5f;
        for (int i = 0; i < 2; ++i) { float& z = ap[i][apW[i]]; float y = z - 0.6f * x; z = x + 0.6f * y; x = y; apW[i] = (apW[i] + 1) % apLen[i]; }
        float g = 0.7f + p.revSize * 0.27f, damp = 0.15f + p.revDamp * 0.6f;
        float o[4];
        for (int i = 0; i < 4; ++i) {
            int scaled = std::max(64, (int)(len[i] * (0.5f + p.revSize * 0.5f)));
            int r = w[i] - scaled; while (r < 0) r += len[i];
            o[i] = d[i][r];
            lp[i] += (o[i] - lp[i]) * (1.0f - damp);
            o[i] = lp[i];
        }
        float sum = (o[0] + o[1] + o[2] + o[3]) * 0.5f;
        for (int i = 0; i < 4; ++i) { d[i][w[i]] = x + (o[i] - sum) * g; w[i] = (w[i] + 1) % len[i]; }
        outL = o[0] + o[2] * 0.6f; outR = o[1] + o[3] * 0.6f;
    }
};

// beat-repeat: records continuously; while active, loops the slice captured at the press
struct Stutter {
    std::vector<float> L, R; int n = 0, w = 0, start = 0, pos = 0, sliceLen = 0; bool active = false; float sr = 48000, fade = 0;
    void prepare(float s) { sr = s; n = (int)(s * 4); L.assign(n, 0); R.assign(n, 0); w = 0; }
    void engage(float beats, float bpm) {
        sliceLen = std::max(32, (int)(beats * 60.0f / std::max(bpm, 30.0f) * sr));
        start = (w - sliceLen + n) % n; pos = 0; active = true;
    }
    void release() { active = false; }
    void process(float& l, float& r) {
        L[w] = l; R[w] = r; w = (w + 1) % n;
        float target = active ? 1.0f : 0.0f; fade += (target - fade) * 0.01f;
        if (fade < 0.001f) return;
        int i = (start + pos) % n; pos = (pos + 1) % std::max(sliceLen, 1);
        float env = std::min(1.0f, std::min(pos, sliceLen - pos) / 64.0f);  // de-click each repeat
        l = lerp(l, L[i] * env, fade); r = lerp(r, R[i] * env, fade);
    }
};

struct Master {
    Svf fl, fr; OnePole dcl, dcr; float sr = 48000; float holdL = 0, holdR = 0; int hc = 0;
    void prepare(float s) {
        sr = s; dcl.set(15.0f, s); dcr.set(15.0f, s);
        fl = Svf(); fr = Svf(); dcl.z = dcr.z = 0; holdL = holdR = 0; hc = 0;
        for (int i = 0; i < LA_N; ++i) laL[i] = laR[i] = 0;
        laW = laHold = 0; laPk = laStep = 0; limG = 1; lvEnv = 0; lvG = 1;
    }
    void process(float& l, float& r, const FxParams& p) {
        if (std::fabs(p.filter) > 0.02f) {
            if (p.filter < 0) { float c = 20000.0f * std::pow(2.0f, p.filter * 9.0f); fl.set(c, 0.9f + std::fabs(p.filter), sr); fr.set(c, 0.9f + std::fabs(p.filter), sr); l = fl.lp(l); r = fr.lp(r); }
            else { float c = 20.0f * std::pow(2.0f, p.filter * 9.0f); fl.set(c, 0.9f + p.filter, sr); fr.set(c, 0.9f + p.filter, sr); l = fl.hp(l); r = fr.hp(r); }
        }
        if (p.crushRate > 0.01f) { int hold = 1 + (int)(p.crushRate * p.crushRate * 30.0f); if (++hc >= hold) { hc = 0; holdL = l; holdR = r; } l = holdL; r = holdR; }
        if (p.crushBits > 0.01f) { float q = std::pow(2.0f, 14.0f - p.crushBits * 11.0f); l = std::round(l * q) / q; r = std::round(r * q) / q; }
        // Dec 2026: DRIVE is exactly linear at 0 (the new default) and its colour is blended in as it goes up (at most 60 %
        // of it). The old curve, softclip(x * dr) / sqrt(dr) at the old default 0.15, was a waveshaper on the whole mix:
        // 11-29 % distortion with the factory presets, up to 35 % with the levels up.
        // The output stage is 1.2x (the old curve's small-signal gain at 0.15 was 1.26x), so the factory loudness stays put.
        const float drv = clampf(p.drive, 0.0f, 1.0f);
        if (drv > 0.001f) {
            const float dr = 1.0f + drv * 4.0f, sg = std::sqrt(dr), g = std::max(kOut, sg), wet = std::min(0.6f, drv * 1.2f);
            const float hl = softclip(l * dr) / sg * (g / sg), hr = softclip(r * dr) / sg * (g / sg);   // the drive's colour (the old curve)
            l = l * g + (hl - l * g) * wet; r = r * g + (hr - r * g) * wet;                         // (the dry part at the same small-signal gain)
        } else { l *= kOut; r *= kOut; }
        l = dcl.hp(l); r = dcr.hp(r);
        // the output is linear: the leveler, then a look-ahead limiter, turn the peaks down instead of bending them
        l *= p.master; r *= p.master;
        leveler(l, r); limiter(l, r);
    }
    static constexpr float kOut = 1.2f;
    // the leveler: when the mix runs hot it turns it down smoothly, a few dB over ~half a second, so the limiter only has
    // the odd peak to catch. Under -4 dBFS it does nothing.
    float lvEnv = 0, lvG = 1;
    void leveler(float& L, float& R) {
        const float pk = std::max(std::fabs(L), std::fabs(R));
        lvEnv += (pk - lvEnv) * (pk > lvEnv ? 1.0f / (0.004f * sr) : 1.0f / (0.35f * sr));   // peak follower: quick up, slow down
        const float th = 0.63f;                                                                 // -4 dBFS
        const float want = lvEnv > th ? std::pow(th / lvEnv, 0.75f) : 1.0f;                     // 4:1 above it
        lvG += (want - lvG) * (want < lvG ? 1.0f / (0.02f * sr) : 1.0f / (0.6f * sr));          // 20 ms down, 600 ms back up
        L *= lvG; R *= lvG;
    }
    // the safety limiter: -1 dBFS ceiling with 1.5 ms look-ahead. The signal is always delayed 1.5 ms (the plug-in reports it
    // to the host) and the gain ramps down in a straight line to reach the peak's level exactly when the peak arrives, then
    // glides back up over 120 ms. (The old one computed its gain from the current sample: it dropped within one sample on
    // every peak, which clips the waveform.)
    static constexpr int LA_N = 1024; float laL[LA_N] = {}, laR[LA_N] = {}, laPk = 0, laStep = 0, limG = 1; int laW = 0, laHold = 0;
    static int lookahead(float rate) { int d = (int)(0.0015f * rate); return d < 8 ? 8 : d > LA_N - 1 ? LA_N - 1 : d; }
    void limiter(float& L, float& R) {
        const float ceil = 0.891f, pk = std::max(std::fabs(L), std::fabs(R));
        const int D = lookahead(sr);
        laL[laW] = L; laR[laW] = R; const int rd = (laW - D + LA_N) % LA_N; laW = (laW + 1) % LA_N;
        L = laL[rd]; R = laR[rd];
        if (pk > laPk) { laPk = pk; laHold = D; const float w = laPk > ceil ? ceil / laPk : 1.0f; if (w < limG) laStep = (w - limG) / (float)D; }
        else if (laHold > 0) --laHold; else laPk += (pk - laPk) * (1.0f / (0.12f * sr));
        const float want = laPk > ceil ? ceil / laPk : 1.0f;
        if (limG > want) limG = std::max(want, limG + laStep); else limG += (want - limG) * (1.0f / (0.12f * sr));
        L = clampf(L * limG, -ceil, ceil); R = clampf(R * limG, -ceil, ceil);   // (the clamp is only a guard: the ramp gets there first)
    }
};

} // namespace dfd
