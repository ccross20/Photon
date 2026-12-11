#ifndef HOLIDAYLIGHTSNODE_H
#define HOLIDAYLIGHTSNODE_H

#include "model/node.h"
#include "model/parameter/booleanparameter.h"
#include "model/parameter/decimalparameter.h"
#include "model/parameter/integerparameter.h"
#include "model/parameter/optionparameter.h"
#include "photon-global.h"

namespace photon {

class ColorPaletteParameter;

// The effects of a fancy plug-in Christmas light strand - steady, chase,
// fades, twinkle, comets and the rest - played over a pixel list in a
// palette's colours, in time with a BPM (or a beat fed from the DJ
// Connector). Writes the pixels itself, so it needs no Pixel Graph.
class HolidayLightsNode : public keira::Node
{
public:
    enum Effect {
        Effect_Steady,
        Effect_Chase,
        Effect_ColorWave,
        Effect_SlowFade,
        Effect_AlternatingFade,
        Effect_ColorCycle,
        Effect_Twinkle,
        Effect_Comet,
        Effect_Wipe,
        Effect_Flash,
        Effect_Combination,
        Effect_Count
    };

    HolidayLightsNode();

    void createParameters() override;
    void evaluate(keira::EvaluationContext *) const override;
    static keira::NodeInformation info();

    // The colour and brightness (0-1) of pixel t_index of t_count for one
    // effect at beat t_beat. Public for tests.
    struct Settings
    {
        QVector<QColor> palette;
        double size = 1.0;        // pixels per colour band (comet: tail length)
        double smoothness = 0.5;  // 0 hard steps .. 1 gliding fades
        double density = 0.5;     // twinkle: how many pixels sparkle at once
        bool reverse = false;
    };
    static QColor pixelColor(Effect, int t_index, int t_count, double t_beat, const Settings &);

protected:
    void parameterWasModified(keira::Parameter *) override;

private:
    PixelListParameter *m_pixelsParam = nullptr;
    ColorPaletteParameter *m_paletteParam = nullptr;
    keira::OptionParameter *m_effectParam = nullptr;
    keira::DecimalParameter *m_bpmParam = nullptr;
    keira::DecimalParameter *m_beatParam = nullptr;
    keira::DecimalParameter *m_beatProgressParam = nullptr;
    keira::DecimalParameter *m_speedParam = nullptr;
    keira::DecimalParameter *m_sizeParam = nullptr;
    keira::DecimalParameter *m_smoothnessParam = nullptr;
    keira::DecimalParameter *m_densityParam = nullptr;
    keira::IntegerParameter *m_cycleParam = nullptr;
    keira::BooleanParameter *m_reverseParam = nullptr;
    keira::DecimalParameter *m_brightnessParam = nullptr;
    keira::IntegerParameter *m_priorityParam = nullptr;

    // The free-running beat, advanced by BPM each frame so a tempo change
    // doesn't make the pattern jump.
    mutable double m_freeBeat = 0.0;
    mutable double m_lastTime = -1.0;
};

} // namespace photon

#endif // HOLIDAYLIGHTSNODE_H
