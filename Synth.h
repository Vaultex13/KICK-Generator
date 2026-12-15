// Synthese d'une percussion "tuyau PVC" (sans dependance a JUCE).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace pvc {

constexpr double sampleRate = 44100.0;
constexpr int oversampling = 4;

struct Params
{
    double note = 43;       // hauteur MIDI du tuyau (43 = environ 98 Hz)
    double drop = 2.5;      // chute de pitch a l'attaque
    double speed = 38;      // vitesse de la chute
    double tube = 0.93;     // resonance creuse, 0.7 a 0.985
    double drive = 3.0;     // saturation
    double harmonics = 0.2; // repliement : ajoute des harmoniques, 0 a 1
    double length = 0.38;   // secondes
    double click = 0.8;     // attaque
    double sub = 0.8;       // grave
    double tone = 9000;     // coupure des aigus (Hz)
    double horn = 0;        // 1 = corne de bateau
};

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    static Biquad make(int type, double freq, double q, double rate)   // 0 bas, 1 haut, 2 bande
    {
        const double w = 2.0 * 3.14159265358979 * std::min(freq, rate * 0.45) / rate;
        const double c = std::cos(w), alpha = std::sin(w) / (2.0 * q), a0 = 1.0 + alpha;
        Biquad f;
        if (type == 0)      { f.b0 = (1 - c) / 2; f.b1 = 1 - c;    f.b2 = f.b0; }
        else if (type == 1) { f.b0 = (1 + c) / 2; f.b1 = -(1 + c); f.b2 = f.b0; }
        else                { f.b0 = alpha;       f.b1 = 0;        f.b2 = -alpha; }
        f.b0 /= a0; f.b1 /= a0; f.b2 /= a0; f.a1 = -2 * c / a0; f.a2 = (1 - alpha) / a0;
        return f;
    }
    double run(double x)
    {
        const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        return y;
    }
};

inline std::vector<float> render(const Params& p)
{
    const int n = (int) (p.length * sampleRate);
    const double base = 440.0 * std::pow(2.0, (p.note - 69.0) / 12.0);

    // 1. Le tuyau : une ligne a retard avec retour inverse, excitee par un claquement.
    std::vector<double> pipe((size_t) n, 0.0), x((size_t) n, 0.0);
    uint32_t seed = 22222;
    double lp = 0.0, phase = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / sampleRate, f = base * (1.0 + p.drop * std::exp(-t * p.speed));
        seed = seed * 1664525u + 1013904223u;
        double exc = ((double) seed / 4294967295.0 * 2.0 - 1.0) * std::exp(-t * 420.0) * p.click;
        if (i < 40) exc += (1.0 - std::cos(2.0 * 3.14159265358979 * i / 39.0)) * p.click * 1.25;

        const double j = i - sampleRate / (2.0 * f);
        double back = 0.0;
        if (j >= 0)
        {
            const size_t k = (size_t) j;
            const double frac = j - (double) k;
            back = pipe[k] * (1 - frac) + pipe[std::min(k + 1, (size_t) n - 1)] * frac;
        }
        lp += 0.55 * (back - lp);
        pipe[(size_t) i] = exc - p.tube * lp;

        phase += 2.0 * 3.14159265358979 * f * 0.5 / sampleRate;
        x[(size_t) i] = pipe[(size_t) i] * std::exp(-t * 9.0) + p.sub * std::sin(phase) * std::exp(-t * 11.0);
    }

    // Corne : deux dents de scie legerement desaccordees et une a l'octave du dessous.
    if (p.horn > 0.5)
    {
        double a = 0.0, b = 0.0, c = 0.0;
        auto saw = [](double& ph, double f)
        {
            const double step = f / sampleRate;
            ph += step; ph -= std::floor(ph);
            double v = 2.0 * ph - 1.0;       // polyBLEP : evite le repliement
            if (ph < step) { const double u = ph / step; v -= u + u - u * u - 1.0; }
            else if (ph > 1.0 - step) { const double u = (ph - 1.0) / step; v -= u * u + u + u + 1.0; }
            return v;
        };
        double smooth = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sampleRate, f = base * (1.0 + p.drop * std::exp(-t * p.speed));
            const double env = (1.0 - std::exp(-t * 300.0)) * std::exp(-t * 4.0);
            double v = 0.45 * saw(a, f * 0.996) + 0.45 * saw(b, f * 1.005) + 0.3 * p.sub * saw(c, f * 0.5);
            smooth += 0.3 * (v - smooth);
            seed = seed * 1664525u + 1013904223u;
            const double hit = ((double) seed / 4294967295.0 * 2.0 - 1.0) * std::exp(-t * 420.0) * p.click;
            x[(size_t) i] = smooth * env + hit * 0.6;
        }
    }

    // 2. EQ -> saturation -> EQ -> saturation, a frequence 4 fois plus haute (moins de repliement).
    const double rate = sampleRate * oversampling;
    auto body = Biquad::make(2, base * 3.0, 3.0, rate);
    auto mid = Biquad::make(2, 900.0, 2.0, rate);
    auto low = Biquad::make(1, 45.0, 0.707, rate);
    auto top1 = Biquad::make(0, p.tone, 0.541, rate), top2 = Biquad::make(0, p.tone, 1.307, rate);
    auto anti1 = Biquad::make(0, 19000.0, 0.541, rate), anti2 = Biquad::make(0, 19000.0, 1.307, rate);

    std::vector<float> out((size_t) n);
    double previous = 0.0;
    for (int i = 0; i < n; ++i)
    {
        double y = 0.0;
        for (int k = 0; k < oversampling; ++k)
        {
            double s = previous + (x[(size_t) i] - previous) * (k + 1.0) / oversampling;
            s += 1.5 * body.run(s);
            s = std::tanh(s * p.drive);
            s = (1.0 - p.harmonics) * s + p.harmonics * std::sin(s * (1.5 + 6.0 * p.harmonics));
            s += 0.8 * mid.run(s);
            s = std::tanh(low.run(s) * 2.2);
            s = top2.run(top1.run(s));
            y = anti2.run(anti1.run(s));
        }
        previous = x[(size_t) i];
        out[(size_t) i] = (float) (y * std::min(1.0, (p.length - i / sampleRate) / 0.03));
    }
    float peak = 1.0e-6f;
    for (float v : out) peak = std::max(peak, std::abs(v));
    for (float& v : out) v *= 0.89f / peak;
    return out;
}

inline Params preset(int i)
{
    Params p;                                                                    // 0 : rond
    if (i == 1) { p.note = 48; p.drop = 4.0; p.tube = 0.96;  p.drive = 5.0; p.harmonics = 0.45; }   // claquant
    if (i == 2) { p.note = 41; p.drop = 1.6; p.tube = 0.975; p.drive = 8.0; p.harmonics = 0.7; }    // sale
    if (i == 3) { p.note = 55; p.drop = 0.6; p.speed = 45; p.drive = 2.2; p.harmonics = 0.08; p.length = 0.6;
                  p.click = 0.5; p.sub = 0.6; p.tone = 4200; p.horn = 1; }               // corne de bateau, G4 dans FL
    return p;
}
}
