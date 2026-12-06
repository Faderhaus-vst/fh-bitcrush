#include "PbPlugin.h"
#include "BitcrushDsp.h"

using namespace juce;

/** FH Bitcrush: Rate, Bits, ADC, DAC, Dither, Quantize, Mix - Latenz 1 Sample. */
class BitcrushProcessor : public pb::Processor
{
public:
    BitcrushProcessor() : pb::Processor (createLayout()) {}

    static pb::Layout createLayout()
    {
        pb::Layout layout;
        layout.add (pb::hzParam ("rate", "param.rate", 50.0f, 48000.0f, 8000.0f));
        layout.add (pb::floatParam ("bits", "param.bits", 1.0f, 16.0f, 8.0f, "Bit", 0.0f, 1));
        layout.add (pb::percentParam ("dither", "param.dither", 0.0f));
        layout.add (pb::percentParam ("mix", "param.mix", 1.0f));
        // hinten angehängt, damit gespeicherte Zustände weiter laden
        layout.add (pb::percentParam ("adc", "param.adc", 1.0f));
        layout.add (pb::percentParam ("dac", "param.dac", 0.0f));
        layout.add (pb::percentParam ("quantize", "param.quantize", 1.0f));
        return layout;
    }

    StringArray getEditorParameters() const override { return { "rate", "bits", "adc", "dac", "dither", "quantize", "mix" }; }
    Point<int> getEditorSize() const override { return { 740, 340 }; }
    std::unique_ptr<Component> createDisplay() override;
    Colour getPluginColour() const override { return Colour (0xFFA3E635); }
    // Erklärende Tooltips für ADC und DAC (Kit übersetzt sie beim Sprachwechsel)
    pb::ControlStyle getControlStyle (const String& id) const override
    {
        pb::ControlStyle s;
        if (id == "adc") s.tooltipKey = "tip.adc";
        if (id == "dac") s.tooltipKey = "tip.dac";
        return s;
    }
    // Werks-Presets: je Kategorie von sanft bis extrem. Nur Abweichungen vom Standard
    // (Rate 8 kHz, Bits 8, Dither 0, ADC 100 %, DAC 0 %, Quantize 100 %, Mix 100 %).
    // Abgestimmt auf das jitterfreie Abtasten und den gleitenden DAC (21.11.): weniger DAC als zuvor, weil er
    // jetzt viel stärker wirkt. Pegel aller Presets innerhalb ~1 dB zum Bypass, keins heller als das Original,
    // nur Funkgerät bewusst dunkel. Die Rate macht den Charakter, der DAC nimmt nur das Zischeln weg.
    // Gleiche Werte stehen im Messtest (Tests/BitcrushTest.cpp, "Werks-Presets").
    std::vector<pb::Preset> getFactoryPresets() const override
    {
        return {
            { "Lo-Fi", "Leicht angestaubt",     { { "rate", 32000 }, { "bits", 12 }, { "dac", 30 } } },
            { "Lo-Fi", "Alter Sampler",         { { "rate", 22050 }, { "bits", 12 }, { "dac", 20 } } },
            { "Lo-Fi", "Rauschende 8 Bit",      { { "rate", 12000 }, { "bits", 8 },  { "dither", 45 }, { "dac", 40 }, { "mix", 90 } } },

            { "Drums", "Drums anrauen",         { { "rate", 20000 }, { "bits", 10 }, { "dac", 30 }, { "mix", 50 } } },
            { "Drums", "Snare zerbröseln",      { { "rate", 10000 }, { "bits", 6 },  { "dac", 40 }, { "mix", 55 } } },

            { "Synth", "Konsolenklang",         { { "rate", 16000 }, { "bits", 8 },  { "dac", 35 } } },
            { "Synth", "Chiptune",              { { "rate", 8000 },  { "bits", 4 },  { "dac", 25 }, { "mix", 85 } } },

            { "Gesang", "Funkgerät",             { { "rate", 6000 },  { "bits", 8 },  { "dither", 30 }, { "dac", 60 } } },

            { "Kreativ", "Zerfall",             { { "rate", 3500 },  { "bits", 6 },  { "dac", 30 }, { "quantize", 50 }, { "mix", 80 } } },
            // 1 Bit ohne Dither lässt Signale unter halber Vollaussteuerung verschwinden; mit Dither bleibt ein
            // verrauschtes 1-Bit-Abbild, wenig beigemischt
            { "Kreativ", "Ein Bit",             { { "rate", 4000 },  { "bits", 1 },  { "dither", 70 }, { "dac", 50 }, { "mix", 20 } } },
        };
    }

    void prepareDsp (double newSampleRate, int maxBlockSize, int numChannels) override
    {
        dsp.prepare (newSampleRate, maxBlockSize, numChannels);
        setDspLatency (BitcrushDsp::latencySamples);
    }

    void resetDsp() override { dsp.reset(); }

    void processDsp (AudioBuffer<float>& buffer) override { dsp.process (buffer, currentSettings()); }

    BitcrushDsp::Settings currentSettings() const
    {
        BitcrushDsp::Settings s;
        s.rateHz = param ("rate");
        s.bits = param ("bits");
        s.dither = param ("dither");
        s.mix = param ("mix");
        s.adc = param ("adc");
        s.dac = param ("dac");
        s.quantize = param ("quantize");
        return s;
    }

private:
    BitcrushDsp dsp;
};

/** Anzeige: zwei Perioden eines Sinus (Referenz) und was der Crusher daraus macht (Treppe in pc). */
class BitcrushDisplay : public pb::Display, private Timer
{
public:
    explicit BitcrushDisplay (BitcrushProcessor& p) : processor (p) { startTimerHz (15); }

    void paintBackground (Graphics& g, Rectangle<float> area, const ds::AluTheme& t, Colour) override
    {
        const auto plot = plotArea (area);
        g.setColour (t.grid);
        for (float v : { 0.45f, -0.45f, 0.9f, -0.9f })
            g.fillRect (Rectangle<float> (plot.getX(), yFor (plot, v), plot.getWidth(), 1.0f));
        for (int i = 1; i < 4; ++i)
            g.fillRect (Rectangle<float> (plot.getX() + plot.getWidth() * (float) i / 4.0f, plot.getY(), 1.0f, plot.getHeight()));
        g.setColour (t.gridStrong);
        g.fillRect (Rectangle<float> (plot.getX(), yFor (plot, 0.0f), plot.getWidth(), 1.0f));
    }

    void paintContent (Graphics& g, Rectangle<float> area, const ds::AluTheme& t, Colour pc) override
    {
        const auto s = processor.currentSettings();
        const double sr = processor.getProcessingSampleRate();
        const float rate = jmin (s.rateHz, (float) sr);

        // Statuszeile oben rechts (Schema 7a, Kit)
        const auto hz = rate >= 1000.0f ? String (rate / 1000.0f, 2) + " kHz" : String (roundToInt (rate)) + " Hz";
        drawStatus (g, area, hz + String::fromUTF8 (" · ") + String (s.bits, 1) + " Bit");

        const auto plot = plotArea (area);

        // Testsignal: 2 Perioden 220 Hz bei der Host-Rate, Sample & Hold wie im DSP
        constexpr double hz220 = 220.0;
        const int samples = jmax (2, (int) (2.0 * sr / hz220));
        Path original, crushed;
        double phase = 1.0;
        float held = 0.0f;
        for (int i = 0; i <= samples; ++i)
        {
            const float x = 0.9f * (float) std::sin (MathConstants<double>::twoPi * hz220 * i / sr);
            phase += rate / sr;
            if (phase >= 1.0)
            {
                phase -= std::floor (phase);
                held = x + s.quantize * (BitcrushDsp::quantise (x, s.bits) - x);
            }
            const float px = plot.getX() + plot.getWidth() * (float) i / (float) samples;
            const float y = x + s.mix * (held - x);
            i == 0 ? original.startNewSubPath (px, yFor (plot, x)) : original.lineTo (px, yFor (plot, x));
            i == 0 ? crushed.startNewSubPath (px, yFor (plot, y)) : crushed.lineTo (px, yFor (plot, y));
        }

        g.setColour (t.reference.withMultipliedAlpha (3.0f));   // Sinus weiß ~25 % (Schema 7a)
        g.strokePath (original, PathStrokeType (1.5f));
        ds::alu::strokeGlow (g, crushed, pc, 2.0f, 2.2f, PathStrokeType::mitered, PathStrokeType::square);
    }

private:
    static Rectangle<float> plotArea (Rectangle<float> area) { return area.reduced (0.0f, 12.0f); }
    static float yFor (Rectangle<float> plot, float v)       { return plot.getCentreY() - v * plot.getHeight() * 0.5f; }

    void timerCallback() override { repaint(); }

    BitcrushProcessor& processor;
};

std::unique_ptr<Component> BitcrushProcessor::createDisplay() { return std::make_unique<BitcrushDisplay> (*this); }

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BitcrushProcessor(); }
