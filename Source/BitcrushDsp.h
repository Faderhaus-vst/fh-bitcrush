#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

/** DSP von FH Bitcrush: Abtastrate senken (Sample & Hold), Bittiefe senken (Quantisierung), Dither, Mix.
    Dazu (wie bei einem echten Wandler): ADC-Qualität = Tiefpass vor dem Abtasten (weniger Aliasing),
    DAC-Qualität = Tiefpass nach dem Halten (glättet die Treppe), Quantize = Anteil der Bit-Reduktion.
    Abgetastet wird auf Bruchteile eines Samples genau (weiche Stufenübergänge, kein Zeit-Jitter):
    Latenz 1 Sample. Alle Regler geglättet. */
class BitcrushDsp
{
public:
    struct Settings
    {
        float rateHz = 8000.0f;   // neue Abtastrate; >= Host-Rate = keine Reduktion
        float bits = 8.0f;        // 1..16 (stufenlos)
        float dither = 0.0f;      // 0..1 (TPDF-Rauschen in Höhe einer Stufe)
        float mix = 1.0f;         // 0..1
        float adc = 1.0f;         // 0..1: Anti-Aliasing-Tiefpass vor dem Abtasten (8. Ordnung bei 0,45 x Rate)
        float dac = 0.0f;         // 0..1: Rekonstruktions-Tiefpass nach dem Halten (Grenzfrequenz gleitet nach unten)
        float quantize = 1.0f;    // 0..1: wie viel der Bit-Reduktion wirkt
    };

    static constexpr int latencySamples = 1;

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset();

    /** Verarbeitet den Block an Ort und Stelle. Einstellungen werden pro Block übernommen und geglättet. */
    void process (juce::AudioBuffer<float>&, const Settings&);

    /** Quantisierung auf 'bits' (Mid-Tread: 0 bleibt 0). Auch für die Anzeige. */
    static float quantise (float x, float bits) noexcept
    {
        const float step = std::exp2 (1.0f - bits);
        return juce::jlimit (-1.0f, 1.0f, step * std::round (x / step));
    }

private:
    /** TPT-Zustandsvariablenfilter, nur Tiefpass. Vier davon = Butterworth 8. Ordnung. */
    struct Lowpass
    {
        float ic1 = 0.0f, ic2 = 0.0f;

        float process (float x, float g, float k) noexcept
        {
            const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
            const float v3 = x - ic2;
            const float v1 = a1 * ic1 + a2 * v3;
            const float v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1;
            ic2 = 2.0f * v2 - ic2;
            return v2;
        }

        void flush() noexcept
        {
            if (std::abs (ic1) < 1.0e-20f) ic1 = 0.0f;
            if (std::abs (ic2) < 1.0e-20f) ic2 = 0.0f;
        }
    };

    double sampleRate = 44100.0;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> rate { 8000.0f };
    juce::SmoothedValue<float> bits { 8.0f }, dither { 0.0f }, mix { 1.0f }, adc { 1.0f }, dac { 0.0f }, quantize { 1.0f };
    double phase = 1.0;
    float held[2] {}, prevIn[2] {}, prevPre[2] {};   // Haltewert, Eingang und gefilterter Eingang des letzten Samples
    float triBase[2] {}, triCarry[2] {};   // Dreiecks-Übergang: Stand ohne die letzte Stufe, deren Rest fürs nächste Sample
    static constexpr int numSections = 4;
    // Dämpfungen k = 1/Q der Butterworth-Abschnitte 8. Ordnung (Q 0,510 / 0,601 / 0,900 / 2,563)
    static constexpr float sectionK[numSections] { 1.9616f, 1.6629f, 1.1111f, 0.3902f };

    static float cascade (Lowpass (&f)[numSections], float x, float g) noexcept
    {
        for (int s = 0; s < numSections; ++s)
            x = f[s].process (x, g, sectionK[s]);
        return x;
    }

    Lowpass adcFilter[2][numSections], dacFilter[2][numSections];
    int signalHold = 0;
    juce::Random rng { 1234 };
    bool firstBlock = true;
};
