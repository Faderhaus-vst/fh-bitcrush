#include "BitcrushDsp.h"

void BitcrushDsp::prepare (double sr, int, int)
{
    sampleRate = sr;
    rate.reset (sr, 0.02);
    for (auto* v : { &bits, &dither, &mix, &adc, &dac, &quantize })
        v->reset (sr, 0.02);
    reset();
}

void BitcrushDsp::reset()
{
    phase = 1.0;   // erstes Sample wird sofort übernommen
    held[0] = held[1] = 0.0f;
    prevIn[0] = prevIn[1] = prevPre[0] = prevPre[1] = 0.0f;
    for (int ch = 0; ch < 2; ++ch)
        triBase[ch] = triCarry[ch] = 0.0f;
    for (int ch = 0; ch < 2; ++ch)
        for (int s = 0; s < numSections; ++s)
            adcFilter[ch][s] = dacFilter[ch][s] = {};
    signalHold = 0;
    firstBlock = true;
}

void BitcrushDsp::process (juce::AudioBuffer<float>& buffer, const Settings& s)
{
    rate.setTargetValue (juce::jlimit (1.0f, (float) sampleRate, s.rateHz));
    bits.setTargetValue (juce::jlimit (1.0f, 16.0f, s.bits));
    dither.setTargetValue (juce::jlimit (0.0f, 1.0f, s.dither));
    mix.setTargetValue (juce::jlimit (0.0f, 1.0f, s.mix));
    adc.setTargetValue (juce::jlimit (0.0f, 1.0f, s.adc));
    dac.setTargetValue (juce::jlimit (0.0f, 1.0f, s.dac));
    quantize.setTargetValue (juce::jlimit (0.0f, 1.0f, s.quantize));

    if (firstBlock)   // beim Laden nicht von den Startwerten hergleiten
    {
        for (auto* v : { &bits, &dither, &mix, &adc, &dac, &quantize })
            v->setCurrentAndTargetValue (v->getTargetValue());
        rate.setCurrentAndTargetValue (rate.getTargetValue());
        firstBlock = false;
    }

    const int numCh = juce::jmin (2, buffer.getNumChannels());
    const int n = buffer.getNumSamples();
    // Dither läuft nur, solange in den letzten 50 ms Signal (> -120 dB) kam: Stille bleibt still
    const int holdSamples = (int) (0.05 * sampleRate);
    const float sr = (float) sampleRate;

    for (int i = 0; i < n; ++i)
    {
        const float r = rate.getNextValue(), b = bits.getNextValue(), d = dither.getNextValue(), m = mix.getNextValue();
        const float qa = quantize.getNextValue();

        // Filter bei 0,45 x neue Rate; nahe der Host-Rate gibt es nichts zu filtern -> Anteil blendet aus
        const float nearFull = juce::jlimit (0.0f, 1.0f, (0.9f * sr - r) / (0.2f * sr));
        const float aAdc = adc.getNextValue() * nearFull, aDac = dac.getNextValue() * nearFull;
        const float fRate = juce::jmin (0.45f * r, 0.45f * sr);
        const float g = (float) std::tan (juce::MathConstants<double>::pi * fRate / sampleRate);

        // DAC = Rekonstruktionsfilter wie hinter einem echten D/A-Wandler: die Grenzfrequenz gleitet mit dem
        // Regler (logarithmisch) von ganz oben (0,45 x Host-Rate) bis 0,45 x neue Rate. Schon bei wenig DAC
        // verschwinden die höchsten Spiegeltöne, bei 100 % bleibt nur das Band unter der neuen Rate.
        // Der Pegel im Durchlassbereich bleibt gleich (kein Überblenden gegen die Treppe -> keine Auslöschung).
        const float fDac = 0.45f * sr * std::pow (fRate / (0.45f * sr), aDac);
        const float gDac = (float) std::tan (juce::MathConstants<double>::pi * fDac / sampleRate);
        const float dacIn = juce::jmin (1.0f, aDac * 20.0f);   // die ersten 5 % blenden den Filter ein (0 % = exakt aus)

        float in[2] {}, pre[2] {};
        float level = 0.0f;
        for (int ch = 0; ch < numCh; ++ch)
        {
            in[ch] = buffer.getSample (ch, i);
            level = juce::jmax (level, std::abs (in[ch]));
            const float lp = cascade (adcFilter[ch], in[ch], g);
            pre[ch] = in[ch] + aAdc * (lp - in[ch]);
        }
        signalHold = level > 1.0e-6f ? holdSamples : juce::jmax (0, signalHold - 1);

        // Abtasten auf Bruchteile eines Samples genau: der Abtastzeitpunkt liegt 'frac' Samples vor i.
        // Der Eingang wird dort interpoliert, und der Ausgang (Intervall i-1..i) mischt alten und neuen
        // Haltewert nach Zeitanteil. So springen die Stufen nicht auf ganze Samples gerundet -> kein
        // Zeit-Jitter, der als kratziges Rauschen in den Höhen landet. Kostet 1 Sample Latenz.
        const double inc = (double) r / sampleRate;   // <= 1, da Rate auf die Host-Rate begrenzt
        phase += inc;
        const float oldHeld[2] { held[0], held[1] };
        float newPart = 0.0f;
        const bool stepNow = phase >= 1.0;
        if (stepNow)
        {
            phase -= std::floor (phase);
            const float frac = (float) juce::jlimit (0.0, 1.0, phase / inc);
            newPart = frac;
            const float step = std::exp2 (1.0f - b);
            const bool ditherOn = d > 0.0f && signalHold > 0;

            for (int ch = 0; ch < numCh; ++ch)
            {
                const float xs = pre[ch] - frac * (pre[ch] - prevPre[ch]);
                float x = xs;
                if (ditherOn)   // TPDF: Summe zweier Gleichverteilungen, +-1 Stufe
                    x += d * step * (rng.nextFloat() - rng.nextFloat());
                held[ch] = qa >= 1.0f ? quantise (x, b) : xs + qa * (quantise (x, b) - xs);
            }
        }

        for (int ch = 0; ch < numCh; ++ch)
        {
            // Übergang über 1 Sample (Rechteck): exakt bei voller Rate
            const float box = oldHeld[ch] + newPart * (held[ch] - oldHeld[ch]);

            // Übergang über 2 Samples (Dreieck = quadratischer BLEP): Stufen deutlich bandbegrenzter,
            // weniger zurückgefaltete Spiegelbilder bei krummen Raten (11 kHz: -57 -> wie die Referenz um -80 dB)
            const float delta = stepNow ? held[ch] - oldHeld[ch] : 0.0f;
            const float tri = triBase[ch] + triCarry[ch] + (stepNow ? delta * 0.5f * newPart * newPart : 0.0f);
            triCarry[ch] = stepNow ? delta * (1.0f - 0.5f * juce::square (1.0f - newPart)) : 0.0f;
            triBase[ch] = held[ch] - delta;   // direkt aus dem Haltewert, damit sich keine Rundung aufsummiert

            // tiefe Raten: Dreieck; nahe der Host-Rate: Rechteck (dort gibt es keine Spiegelbilder im Hörbereich)
            const float out = box + nearFull * (tri - box);
            const float smooth = cascade (dacFilter[ch], out, gDac);
            const float wet = dacIn > 0.0f ? out + dacIn * (smooth - out) : out;
            buffer.setSample (ch, i, (1.0f - m) * prevIn[ch] + m * wet);   // trocken ebenfalls 1 Sample verzögert
            prevIn[ch] = in[ch];
            prevPre[ch] = pre[ch];
        }
    }

    for (int ch = 0; ch < 2; ++ch)
        for (int s2 = 0; s2 < numSections; ++s2)
        {
            adcFilter[ch][s2].flush();
            dacFilter[ch][s2].flush();
        }
}
