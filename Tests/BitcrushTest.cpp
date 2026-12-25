// Messprogramm für FH Bitcrush - läuft im Release-CI, Release nur wenn alles grün ist.
#include "BitcrushDsp.h"
#include "PbTest.h"

using namespace pbtest;

int main()
{
    Report r ("FH Bitcrush");
    constexpr double sr = 48000.0;

    auto make = [&] { auto d = std::make_unique<BitcrushDsp>(); d->prepare (sr, 512, 2); return d; };

    // Volle Rate, 16 Bit: Signal bleibt innerhalb einer 16-Bit-Stufe, Latenz 1 Sample (sub-sample-genaues Halten)
    {
        auto dsp = make();
        BitcrushDsp::Settings s;
        s.rateHz = 48000.0f;
        s.bits = 16.0f;
        auto x = sine (997.0, 0.5, sr, 0.5f);
        const auto original = x;
        dsp->process (x, s);
        float err = 0.0f;
        for (int i = 1; i < x.getNumSamples(); ++i)
            err = juce::jmax (err, std::abs (x.getSample (0, i) - original.getSample (0, i - 1)));
        r.check (err <= 0.5f / 32768.0f + 1.0e-7f, "48 kHz / 16 Bit: Fehler höchstens eine halbe Stufe (" + fmt (err * 32768.0f, 3) + " LSB)");

        auto dsp2 = make();
        auto imp = impulse (1024, 100);
        dsp2->process (imp, s);
        r.check (indexOfPeak (imp) == 100 + BitcrushDsp::latencySamples && BitcrushDsp::latencySamples == 1,
                 "Latenz " + juce::String (indexOfPeak (imp) - 100) + " Sample (gemeldet " + juce::String (BitcrushDsp::latencySamples) + ")");
    }

    // 4 Bit: alle Werte liegen auf dem Raster 1/8
    {
        auto dsp = make();
        BitcrushDsp::Settings s;
        s.rateHz = 48000.0f;
        s.bits = 4.0f;
        auto x = noise (0.5, sr, 0.9f);
        dsp->process (x, s);
        float off = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < x.getNumSamples(); ++i)
            {
                const float v = x.getSample (ch, i) * 8.0f;
                off = juce::jmax (off, std::abs (v - std::round (v)));
            }
        r.check (off < 1.0e-5f, "4 Bit: alle Werte auf dem Raster 1/8 (Abweichung " + fmt (off, 6) + ")");
    }

    // Rate 1000 Hz: Rauschen ändert sich genau ~1000-mal pro Sekunde
    for (float rateHz : { 1000.0f, 6000.0f })
    {
        auto dsp = make();
        BitcrushDsp::Settings s;
        s.rateHz = rateHz;
        s.bits = 16.0f;
        auto x = noise (1.0, sr, 0.5f);
        dsp->process (x, s);
        // Haltestufen zählen: Läufe gleicher Werte ab 2 Samples (der Übergang zwischen zwei Stufen ist
        // ein einzelnes gemischtes Sample, weil auf Bruchteile eines Samples genau abgetastet wird)
        int changes = 0, run = 1;
        for (int i = 1; i < x.getNumSamples(); ++i)
        {
            if (x.getSample (0, i) == x.getSample (0, i - 1)) { if (++run == 2) ++changes; }
            else run = 1;
        }
        r.check (std::abs (changes - (int) rateHz) <= 2,
                 "Rate " + juce::String ((int) rateHz) + " Hz: " + juce::String (changes) + " neue Werte pro Sekunde");
    }

    // Dither: ein Sinus unterhalb einer halben 4-Bit-Stufe verschwindet ohne Dither, mit Dither bleibt er hörbar
    {
        BitcrushDsp::Settings s;
        s.rateHz = 48000.0f;
        s.bits = 4.0f;
        auto quiet = sine (500.0, 1.0, sr, 0.05f);   // halbe Stufe = 0,0625
        auto a = quiet, b = quiet;
        make()->process (a, s);
        s.dither = 1.0f;
        make()->process (b, s);
        const float withoutDither = magnitudeAt (a, 500.0, sr, 0, 4800, 43200);
        const float withDither = magnitudeAt (b, 500.0, sr, 0, 4800, 43200);
        r.check (withoutDither < 1.0e-6f && near (withDither, 0.05f, 0.01f),
                 "Dither: leiser Sinus ohne Dither weg, mit Dither erhalten (" + fmt (toDb (withDither), 1) + " dB, soll -26,0)");
    }

    // Mix 0: Signal exakt unverändert
    {
        auto dsp = make();
        BitcrushDsp::Settings s;
        s.bits = 2.0f;
        s.rateHz = 500.0f;
        s.mix = 0.0f;
        auto x = noise (0.5, sr, 0.5f);
        const auto original = x;
        dsp->process (x, s);
        float diff = 0.0f;
        for (int i = 1; i < x.getNumSamples(); ++i)
            diff = juce::jmax (diff, std::abs (x.getSample (1, i) - original.getSample (1, i - 1)));
        r.check (diff < 1.0e-7f, "Mix 0 %: Signal unverändert (1 Sample verzögert wie der Effekt)");
    }

    // Mix 0 -> 100 % gleitet: Gleichspannung 0,3 bei 1 Bit (-> 0) wird ohne Sprung leiser
    {
        auto dsp = make();
        BitcrushDsp::Settings s;
        s.bits = 1.0f;
        s.rateHz = 48000.0f;
        s.mix = 0.0f;
        auto x = silence (0.2, sr);
        for (int i = 0; i < x.getNumSamples(); ++i)
            x.setSample (0, i, 0.3f), x.setSample (1, i, 0.3f);
        juce::AudioBuffer<float> first (x.getArrayOfWritePointers(), 2, 0, 4800), second (x.getArrayOfWritePointers(), 2, 4800, 4800);
        dsp->process (first, s);
        s.mix = 1.0f;
        dsp->process (second, s);
        const Buffer settled (x.getArrayOfWritePointers(), 2, 1, x.getNumSamples() - 1);   // ab Sample 1 (Latenz)
        r.check (maxStep (settled) < 0.001f && std::abs (x.getSample (0, 9599)) < 1.0e-4f,
                 "Mix-Änderung ohne Sprung (größter Schritt " + fmt (maxStep (settled), 5) + ")");
    }

    // Stille bleibt still - auch mit vollem Dither; lautes Rauschen: keine ungültigen Werte
    {
        auto dsp = make();
        BitcrushDsp::Settings s;
        s.dither = 1.0f;
        s.bits = 1.0f;
        auto x = noise (0.5, sr, 1.0f);
        dsp->process (x, s);
        r.check (allFinite (x), "lautes Rauschen: keine ungültigen Werte");

        auto quiet = silence (1.0, sr);
        dsp->process (quiet, s);
        r.check (peak (quiet, 9600) < 1.0e-9f, "Stille bleibt still (auch mit Dither 100 %)");
    }

    // ADC-Qualität: 7 kHz bei Rate 8 kHz spiegelt sich ohne Filter auf 1 kHz, mit Filter kaum noch
    {
        auto aliasDb = [&] (float adc)
        {
            BitcrushDsp::Settings s;
            s.bits = 16.0f;
            s.adc = adc;
            auto x = sine (7000.0, 1.0, sr, 0.5f);
            make()->process (x, s);
            return toDb (magnitudeAt (x, 1000.0, sr, 0, 12000, 36000)) - toDb (0.5f);
        };
        const float without = aliasDb (0.0f), with = aliasDb (1.0f);
        r.check (without > -3.0f && with < -40.0f,
                 "ADC 0 % -> Spiegelung bei 1 kHz " + fmt (without, 1) + " dB, ADC 100 % -> " + fmt (with, 1) + " dB");
    }

    // DAC-Qualität: die Treppe (Spiegelbild 7 kHz eines 1-kHz-Tons bei Rate 8 kHz) wird geglättet
    {
        auto imageDb = [&] (float dac)
        {
            BitcrushDsp::Settings s;
            s.bits = 16.0f;
            s.dac = dac;
            auto x = sine (1000.0, 1.0, sr, 0.5f);
            make()->process (x, s);
            return toDb (magnitudeAt (x, 7000.0, sr, 0, 12000, 36000)) - toDb (0.5f);
        };
        const float without = imageDb (0.0f), with = imageDb (1.0f);
        r.check (without > -25.0f && with < -40.0f,
                 "DAC 0 % -> Spiegelbild 7 kHz " + fmt (without, 1) + " dB, DAC 100 % -> " + fmt (with, 1) + " dB");

        // Hörtest "DAC macht zu wenig": die Grenzfrequenz gleitet. Schon 25 % nimmt die höchsten Spiegeltöne
        // (440 Hz, Rate 8 kHz -> 15,56 kHz) weg (Referenz: > 10 kHz -60 dB bei 25 %), der Grundton bleibt gleich laut
        auto dacAt = [&] (float dac, double hz)
        {
            BitcrushDsp::Settings s;
            s.bits = 16.0f;
            s.dac = dac;
            auto x = sine (440.0, 1.0, sr, 0.5f);
            make()->process (x, s);
            return toDb (magnitudeAt (x, hz, sr, 0, 12000, 24000)) - toDb (0.5f);
        };
        const float high0 = dacAt (0.0f, 15560.0), high25 = dacAt (0.25f, 15560.0), high50 = dacAt (0.5f, 15560.0);
        r.check (high0 > -40.0f && high25 < -45.0f && high50 < -60.0f,
                 "DAC gleitet: Spiegelton 15,6 kHz bei 0/25/50 % " + fmt (high0, 1) + " / " + fmt (high25, 1) + " / " + fmt (high50, 1) + " dB");
        float worst = 0.0f;
        for (float dac : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
            worst = juce::jmax (worst, std::abs (dacAt (dac, 440.0) - dacAt (0.0f, 440.0)));
        r.check (worst < 0.3f, "DAC: Grundton 440 Hz bleibt gleich laut (größte Abweichung " + fmt (worst, 2) + " dB)");
    }

    // Quantize 0 %: keine Bit-Reduktion, auch bei 2 Bit
    {
        BitcrushDsp::Settings s;
        s.rateHz = 48000.0f;
        s.bits = 2.0f;
        s.quantize = 0.0f;
        auto x = noise (0.5, sr, 0.5f);
        const auto original = x;
        make()->process (x, s);
        float diff = 0.0f;
        for (int i = 1; i < x.getNumSamples(); ++i)
            diff = juce::jmax (diff, std::abs (x.getSample (0, i) - original.getSample (0, i - 1)));
        r.check (diff < 1.0e-6f, "Quantize 0 %: keine Bit-Reduktion (Abweichung " + fmt (diff, 7) + ")");
    }

    // Standardwerte: 1 kHz bei -18 dBFS bleibt etwa gleich laut (Referenz -0,4 dB)
    {
        auto x = sine (1000.0, 1.0, sr, juce::Decibels::decibelsToGain (-18.0f));
        make()->process (x, BitcrushDsp::Settings {});
        const float gain = toDb (magnitudeAt (x, 1000.0, sr, 0, 12000, 36000)) + 18.0f;
        r.check (std::abs (gain) < 0.5f, "Standardwerte, -18 dBFS: " + fmt (gain, 2) + " dB (soll 0 +-0,5)");
    }

    // Hörtest "mehr Höhen als die Referenz": kein Zeit-Jitter beim Abtasten. 440 Hz, 16 Bit -> zwischen Grundton und
    // erstem Spiegelbild (1,5 kHz .. Rate - 1,5 kHz) bleibt es leise. Referenz: -96 dB bei 8 kHz; vorher PB -54 dB.
    {
        for (float rate : { 8000.0f, 11000.0f, 16000.0f })
        {
            BitcrushDsp::Settings s;
            s.rateHz = rate;
            s.bits = 16.0f;
            auto x = sine (440.0, 1.0, sr, 0.5f);
            make()->process (x, s);
            // 0,5 s Fenster = ganze Perioden von Grundton und Spiegelbildern; alle 2-Hz-Bins im Band aufsummiert
            double band = 0.0;
            for (double f = 1500.0; f <= rate - 1500.0; f += 2.0)
                band += juce::square ((double) magnitudeAt (x, f, sr, 0, 12000, 24000));
            const float between = toDb ((float) std::sqrt (band)) - toDb (magnitudeAt (x, 440.0, sr, 0, 12000, 24000));
            r.check (between < -70.0f, "Rate " + juce::String ((int) rate) + " Hz, 16 Bit: zwischen Grundton und Spiegelbild "
                                           + fmt (between, 1) + " dB (soll < -70, ohne Zeit-Jitter)");
        }
    }

    // Werks-Presets (gleiche Werte wie in Plugin.cpp): auf Musik (Sägezahn-Akkord bis 12 kHz + Rauschen)
    // ist keins deutlich lauter oder leiser als der Bypass, keins heller als das Original (nicht kratzig)
    // und keins ganz ohne Höhen (nicht dumpf; Funkgerät ist absichtlich das dunkelste)
    {
        auto music = [&]
        {
            Buffer b (2, 48000);
            juce::Random rng (7);
            float pink = 0.0f;
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                double v = 0.0;
                for (double f0 : { 110.0, 138.6, 164.8 })
                    for (int k = 1; f0 * k < 12000.0; ++k)
                        v += std::sin (juce::MathConstants<double>::twoPi * f0 * k * i / sr) / k;
                const float w = rng.nextFloat() * 2.0f - 1.0f;
                pink = 0.99f * pink + 0.1f * w;
                v = 0.08 * v + 0.03 * (pink + 0.3f * w);
                b.setSample (0, i, (float) v);
                b.setSample (1, i, (float) v);
            }
            return b;
        };
        auto highDb = [&] (Buffer x)   // Anteil über 6 kHz zum Gesamtpegel (Hochpass 4. Ordnung)
        {
            const float total = rmsDb (x, 12000, 36000);
            juce::IIRFilter hp[2];
            for (auto& f : hp)
            {
                f.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, 6000.0));
                f.processSamples (x.getWritePointer (0), x.getNumSamples());
            }
            return rmsDb (x, 12000, 36000) - total;
        };
        struct P { const char* name; float rate, bits, dither, dac, quantize, mix; };
        const P presets[] {
            { "Leicht angestaubt", 32000.0f, 12.0f, 0.0f,  0.30f, 1.0f, 1.0f },
            { "Alter Sampler",     22050.0f, 12.0f, 0.0f,  0.20f, 1.0f, 1.0f },
            { "Rauschende 8 Bit",  12000.0f,  8.0f, 0.45f, 0.40f, 1.0f, 0.9f },
            { "Drums anrauen",     20000.0f, 10.0f, 0.0f,  0.30f, 1.0f, 0.5f },
            { "Snare zerbröseln",  10000.0f,  6.0f, 0.0f,  0.40f, 1.0f, 0.55f },
            { "Konsolenklang",     16000.0f,  8.0f, 0.0f,  0.35f, 1.0f, 1.0f },
            { "Chiptune",           8000.0f,  4.0f, 0.0f,  0.25f, 1.0f, 0.85f },
            { "Funkgerät",          6000.0f,  8.0f, 0.3f,  0.60f, 1.0f, 1.0f },
            { "Zerfall",            3500.0f,  6.0f, 0.0f,  0.30f, 0.5f, 0.8f },
            { "Ein Bit",            4000.0f,  1.0f, 0.7f,  0.50f, 1.0f, 0.2f },
        };
        const auto input = music();
        const float inLevel = rmsDb (input, 12000, 36000), inHigh = highDb (input);
        for (const auto& p : presets)
        {
            BitcrushDsp::Settings s;
            s.rateHz = p.rate; s.bits = p.bits; s.dither = p.dither; s.dac = p.dac; s.quantize = p.quantize; s.mix = p.mix;
            auto x = input;
            make()->process (x, s);
            const float level = rmsDb (x, 12000, 36000) - inLevel, high = highDb (x);
            r.check (std::abs (level) < 1.5f && high < inHigh + 1.0f && high > -40.0f,
                     juce::String::fromUTF8 (p.name) + ": Pegel " + fmt (level, 1) + " dB, über 6 kHz " + fmt (high, 1)
                         + " dB (Original " + fmt (inHigh, 1) + ", soll +-1,5 / nicht heller / > -40)");
        }
    }

    return r.finish();
}
