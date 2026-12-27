#include "PluginEditor.h"
#include <cstdio>
#include <map>

static float hz (const std::vector<float>& x, double sr)   // autocorrelation peak
{
    const int a = (int) x.size() / 2, n = 8192; double best = -1e18; int bt = 100; std::vector<double> c (700);
    for (int t = 60; t < 650; ++t) { double s = 0; for (int i = 0; i < n; ++i) s += x[a+i] * x[a+i+t]; c[t] = s; if (s > best) best = s; }
    for (int t = 61; t < 649; ++t) if (c[t] > 0.9 * best && c[t] >= c[t-1] && c[t] >= c[t+1]) { bt = t; break; }
    const double d = c[bt-1] - 2*c[bt] + c[bt+1];
    return (float) (sr / (bt + 0.5 * (c[bt-1] - c[bt+1]) / d));
}

static void stability (double sr, float f0, bool low)
{
    TrueNoteProcessor p;
    auto set = [&] (const char* id, float v) { if (auto* q = p.apvts.getParameter (id)) q->setValueNotifyingHost (q->convertTo0to1 (v)); };
    set ("speed", 100); set ("freedom", 0); set ("lowlat", low ? 1.f : 0.f);
    p.setRateAndBufferSizeDetails (sr, 128); p.prepareToPlay (sr, 128);
    juce::Random rnd (1); juce::MidiBuffer mb; std::vector<float> o; double ph = 0; juce::int64 n = 0;
    for (int b = 0; b < 1200; ++b)
    {
        juce::AudioBuffer<float> buf (2, 128);
        for (int i = 0; i < 128; ++i, ++n)
        {   // voice-like: vibrato +-40 cents, strong 2nd harmonic, breath noise
            ph += 2 * juce::MathConstants<double>::pi * f0 * std::pow (2.0, 0.4 * std::sin (2 * 3.14159265 * 5 * n / sr) / 12) / sr;
            float s = (float) (0.12 * std::sin (ph) + 0.2 * std::sin (2 * ph) + 0.08 * std::sin (3 * ph) + 0.04 * std::sin (5 * ph))
                      + 0.01f * (rnd.nextFloat() - 0.5f);
            buf.setSample (0, i, s); buf.setSample (1, i, s);
        }
        p.processBlock (buf, mb);
        for (int i = 0; i < 128; ++i) o.push_back (buf.getSample (0, i));
    }
    const double target = 440.0 * std::pow (2.0, std::round (12 * std::log2 (f0 / 440.0)) / 12);
    double sum = 0, worst = 0; int count = 0, bad = 0; const int w = 2048;
    for (size_t a = (size_t) sr / 2; a + w + 1000 < o.size(); a += 1024)
    {
        const int lo = (int) (sr / target * 0.75), hi = (int) (sr / target * 1.33); int bt = lo; double best = -1e18; std::vector<double> c ((size_t) hi + 2);
        for (int t = lo - 1; t <= hi + 1; ++t) { double x = 0, e = 0; for (int i = 0; i < w; ++i) { x += o[a+i] * o[a+i+t]; e += o[a+i+t] * o[a+i+t]; } c[(size_t) t] = x / std::sqrt (e + 1e-9); if (t >= lo && t <= hi && c[(size_t) t] > best) { best = c[(size_t) t]; bt = t; } }
        const double d = c[(size_t) bt-1] - 2*c[(size_t) bt] + c[(size_t) bt+1];
        const double f = sr / (bt + 0.5 * (c[(size_t) bt-1] - c[(size_t) bt+1]) / d), err = std::abs (1200 * std::log2 (f / target));
        sum += err; worst = std::max (worst, err); ++count; bad += err > 25;
    }
    printf ("stability %.0f Hz low=%d latency=%.2f ms: mean %.1f cents, worst %.1f, frames off>25c %d/%d\n", f0, (int) low,
            1000.0 * p.getLatencySamples() / sr, sum / count, worst, bad, count);
}

static void melody (double sr, bool low, float noise = 0.f)   // changing notes, each sung 30 cents sharp, with scoops
{
    TrueNoteProcessor p;
    auto set = [&] (const char* id, float v) { if (auto* q = p.apvts.getParameter (id)) q->setValueNotifyingHost (q->convertTo0to1 (v)); };
    set ("speed", 100); set ("freedom", 0); set ("lowlat", low ? 1.f : 0.f);
    p.setRateAndBufferSizeDetails (sr, 128); p.prepareToPlay (sr, 128);
    const int notes[] = { 57, 59, 60, 64, 62, 55, 57, 65, 64, 60, 59, 57 };
    const int len = (int) (0.3 * sr); std::vector<float> o; juce::MidiBuffer mb; double ph = 0; int n = 0;
    while (n < len * 12)
    {
        juce::AudioBuffer<float> buf (2, 128);
        for (int i = 0; i < 128; ++i, ++n)
        {
            const int k = std::min (11, n / len); const double t = (n - k * len) / sr;
            const double midi = notes[k] + 0.3 - 0.8 * std::exp (-t / 0.03);
            ph += 2 * juce::MathConstants<double>::pi * 440 * std::pow (2.0, (midi - 69) / 12) / sr;
            static juce::Random rnd (7); const float s = (float) (0.12 * std::sin (ph) + 0.2 * std::sin (2 * ph) + 0.08 * std::sin (3 * ph)) + noise * (rnd.nextFloat() - 0.5f);
            buf.setSample (0, i, s); buf.setSample (1, i, s);
        }
        p.processBlock (buf, mb);
        for (int i = 0; i < 128; ++i) o.push_back (buf.getSample (0, i));
    }
    const int lat = p.getLatencySamples(), w = 1024; int bad = 0, count = 0;
    for (int k = 0; k < 12; ++k)
        for (int a = k * len + (int) (0.06 * sr); a + 2 * w < (k + 1) * len; a += 512)
        {
            const double f = 440 * std::pow (2.0, (notes[k] - 69) / 12.0); const int lo = (int) (sr / f * 0.75), hi = (int) (sr / f * 1.33);
            int bt = lo; double best = -1e18; std::vector<double> c ((size_t) hi + 2);
            for (int t = lo - 1; t <= hi + 1; ++t) { double x = 0, e = 0; for (int i = 0; i < w; ++i) { const float v = o[(size_t) (a+lat+i+t)]; x += o[(size_t) (a+lat+i)] * v; e += v * v; } c[(size_t) t] = x / std::sqrt (e + 1e-9); if (t >= lo && t <= hi && c[(size_t) t] > best) { best = c[(size_t) t]; bt = t; } }
            const double d = c[(size_t) bt-1] - 2*c[(size_t) bt] + c[(size_t) bt+1];
            const double g = sr / (bt + 0.5 * (c[(size_t) bt-1] - c[(size_t) bt+1]) / d);
            bad += std::abs (1200 * std::log2 (g / f)) > 20; ++count; if (std::getenv ("DBG") && std::abs (1200 * std::log2 (g / f)) > 20) printf ("  low=%d n%d at %.0fms %.0fc\n", (int) low, k, 1000.0 * (a - k * len) / sr, 1200 * std::log2 (g / f));
        }
    printf ("melody low=%d noise=%.2f: frames off>20c %d/%d\n", (int) low, noise, bad, count);
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const double sr = 48000;
    auto run = [&] (std::map<juce::String, float> set, std::vector<float>* right = nullptr)
    {
        TrueNoteProcessor p;
        for (auto& kv : set) { auto* q = p.apvts.getParameter (kv.first); q->setValueNotifyingHost (q->convertTo0to1 (kv.second)); }
        p.setRateAndBufferSizeDetails (sr, 256); p.prepareToPlay (sr, 256);
        std::vector<float> outL; double ph = 0; juce::MidiBuffer mb;
        for (int b = 0; b < 400; ++b)
        {
            juce::AudioBuffer<float> buf (2, 256);
            for (int i = 0; i < 256; ++i)
            {
                ph += 2 * juce::MathConstants<double>::pi * 228.0 / sr;   // 37 cents sharp of A3
                float s = 0; for (int k = 1; k <= 8; ++k) s += (float) (std::sin (k * ph) / k) * 0.2f;
                buf.setSample (0, i, s); buf.setSample (1, i, s);
            }
            p.processBlock (buf, mb);
            for (int i = 0; i < 256; ++i) { outL.push_back (buf.getSample (0, i)); if (right) right->push_back (buf.getSample (1, i)); }
        }
        return outL;
    };
    auto rms = [] (const std::vector<float>& x) { double s = 0; for (size_t i = x.size()/2; i < x.size(); ++i) s += x[i]*x[i]; return std::sqrt (s / (x.size()/2)); };

    for (bool low : { false, true }) for (float f : { 112.f, 224.f, 447.f }) stability (sr, f, low);
    melody (sr, false); melody (sr, true); melody (sr, false, 0.2f); melody (sr, true, 0.2f);
    printf ("input 228.0 Hz\n");
    printf ("speed100 %.1f (want 220.0)\n", hz (run ({{"speed",100},{"freedom",0}}), sr));
    printf ("flex0    %.1f (want 228)\n",   hz (run ({{"speed",100},{"flex",0},{"freedom",0}}), sr));
    printf ("free100  %.1f (want 228)\n",   hz (run ({{"speed",100},{"freedom",100}}), sr));
    printf ("mix0     %.1f (want 228)\n",   hz (run ({{"mix",0}}), sr));
    printf ("robot100 %.1f rms %.3f\n",     hz (run ({{"robot",100}}), sr), rms (run ({{"robot",100}})));
    std::vector<float> r;
    auto l = run ({{"h1on",1},{"h1int",7},{"h1pan",-100}}, &r);
    printf ("pan -100: L %.3f R %.3f (L must be larger)\n", rms (l), rms (r));
    r.clear(); l = run ({{"h1on",1},{"h1int",7},{"h1pan",100}}, &r);
    printf ("pan +100: L %.3f R %.3f (R must be larger)\n", rms (l), rms (r));

    TrueNoteProcessor p;
    p.apvts.getParameter ("speed")->setValueNotifyingHost (0.f);
    p.resetToDefaults();
    printf ("reset speed=%.0f (want 70)\n", p.apvts.getRawParameterValue ("speed")->load());

    if (argc > 1)
    {
        std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
        p.setRateAndBufferSizeDetails (sr, 256); p.prepareToPlay (sr, 256);
        double ph = 0; juce::MidiBuffer mb;
        for (int b = 0; b < 200; ++b)
        {
            juce::AudioBuffer<float> buf (2, 256);
            for (int i = 0; i < 256; ++i)
            {
                ph += 2 * juce::MathConstants<double>::pi * 223.0 / sr;
                float s = 0; for (int k = 1; k <= 20; ++k) s += (float) (std::sin (k * ph) / k) * (k == 3 || k == 4 ? 0.5f : 0.15f);
                buf.setSample (0, i, s); buf.setSample (1, i, s);
            }
            p.processBlock (buf, mb);
        }
        for (int i = 0; i < 20; ++i) static_cast<TrueNoteEditor*> (e.get())->refresh();
        auto img = e->createComponentSnapshot (e->getLocalBounds());
        juce::File f (argv[1]); f.deleteFile(); juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (img, os);
    }
}
