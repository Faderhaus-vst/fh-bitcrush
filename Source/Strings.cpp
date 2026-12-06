// FH Bitcrush: Wörterbuch Englisch/Deutsch (Schlüssel, Englisch, Deutsch). Anleitung: FH Kit\I18N.md.
#include "PbI18n.h"

const pb::i18n::Table& pb::i18n::pluginStrings()
{
    static const Table table {
        { "param.rate",     "Rate",     "Rate" },
        { "param.bits",     "Bits",     "Bits" },
        { "param.dither",   "Dither",   "Dither" },
        { "param.mix",      "Mix",      "Mix" },
        { "param.adc",      "ADC",      "ADC" },
        { "param.dac",      "DAC",      "DAC" },
        { "param.quantize", "Quantize", "Quantize" },

        { "tip.adc", "ADC: low-pass before sampling. Removes tones above half the new rate so they don't fold back as "
                     "metallic aliasing. 0 % = raw, 100 % = clean.",
                     "ADC: Tiefpass vor dem Abtasten. Entfernt Töne über der halben neuen Rate, damit sie nicht als "
                     "metallische Spiegeltöne zurückfalten. 0 % = roh, 100 % = sauber." },
        { "tip.dac", "DAC: reconstruction filter like after a real D/A converter. Turning it up slides a steep low-pass "
                     "down and smooths the steps: less fizz and fewer high mirror tones. 0 % = hard steps, "
                     "100 % = smooth, only the band below the new rate remains.",
                     "DAC: Rekonstruktionsfilter wie hinter einem echten D/A-Wandler. Aufdrehen schiebt einen steilen "
                     "Tiefpass nach unten und glättet die Stufen: weniger Zischeln und weniger hohe Spiegeltöne. "
                     "0 % = harte Stufen, 100 % = glatt, nur das Band unter der neuen Rate bleibt." },

        // Werks-Presets: der bisherige deutsche Name bleibt der Schlüssel (steht in gespeicherten Projekten)
        { "Leicht angestaubt", "Slightly Dusty",  "Leicht angestaubt" },
        { "Alter Sampler",     "Old Sampler",     "Alter Sampler" },
        { "Rauschende 8 Bit",  "Noisy 8 Bit",     "Rauschende 8 Bit" },
        { "Drums anrauen",     "Rough Drums",     "Drums anrauen" },
        { "Snare zerbröseln",  "Crumbled Snare",  "Snare zerbröseln" },
        { "Konsolenklang",     "Console Sound",   "Konsolenklang" },
        { "Funkgerät",         "Walkie-Talkie",   "Funkgerät" },
        { "Zerfall",           "Disintegration",  "Zerfall" },
        { "Ein Bit",           "One Bit",         "Ein Bit" },
    };
    return table;
}
