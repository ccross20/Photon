#include <cmath>
#include "holidaylightsnode.h"
#include "graph/parameter/pixellistparameter.h"
#include "graph/parameter/colorpaletteparameter.h"
#include "routine/routineevaluationcontext.h"
#include "fixture/fixture.h"
#include "fixture/fixturecollection.h"
#include "fixture/capability/colorcapability.h"
#include "pixel/pixelsource.h"
#include "project/project.h"
#include "scene/scenemanager.h"
#include "scene/sceneobject.h"
#include "photoncore.h"

namespace photon {

namespace {

const QStringList kEffectNames = {
    "Steady", "Chase", "Color Wave", "Slow Fade", "Alternating Fade", "Color Cycle",
    "Twinkle", "Comet", "Wipe", "Flash", "Combination",
};

// Classic multicolour C9 bulbs, for when no palette is connected.
const QVector<QColor> kDefaultPalette = {
    QColor(255, 0, 0), QColor(0, 255, 0), QColor(0, 0, 255), QColor(255, 90, 0), QColor(255, 200, 0),
};

constexpr double kTwoPi = 6.283185307179586;

double frac(double x) { return x - std::floor(x); }
double smoothstep(double x) { x = std::clamp(x, 0.0, 1.0); return x * x * (3.0 - 2.0 * x); }

int wrap(long long i, int n) { const long long m = i % n; return int(m < 0 ? m + n : m); }

// A small integer hash, for per-pixel randomness that's the same every frame.
quint32 hash(quint32 x)
{
    x ^= x >> 16; x *= 0x7feb352d;
    x ^= x >> 15; x *= 0x846ca68b;
    x ^= x >> 16;
    return x;
}
double hash01(quint32 x) { return hash(x) / 4294967295.0; }

QColor mix(const QColor &a, const QColor &b, double t)
{
    return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * t),
                            float(a.greenF() + (b.greenF() - a.greenF()) * t),
                            float(a.blueF() + (b.blueF() - a.blueF()) * t));
}

QColor scaled(const QColor &c, double level)
{
    level = std::clamp(level, 0.0, 1.0);
    return QColor::fromRgbF(float(c.redF() * level), float(c.greenF() * level), float(c.blueF() * level));
}

// The palette along a line: band k is colour k, and the last `softness` of
// each band blends into the next.
QColor paletteAt(const QVector<QColor> &p, double x, double softness)
{
    const int n = int(p.size());
    const double k = std::floor(x);
    const QColor &a = p[wrap((long long)k, n)];
    if(softness <= 0.0)
        return a;
    const double t = smoothstep((x - k - (1.0 - softness)) / softness);
    return t <= 0.0 ? a : mix(a, p[wrap((long long)k + 1, n)], t);
}

// How far through a step's transition: 0 for its whole length with
// smoothness 0, a full-length glide with smoothness 1.
double stepBlend(double beat, double smoothness)
{
    if(smoothness <= 0.0)
        return 0.0;
    return smoothstep((frac(beat) - (1.0 - smoothness)) / smoothness);
}

} // namespace

keira::NodeInformation HolidayLightsNode::info()
{
    keira::NodeInformation toReturn([](){return new HolidayLightsNode;});
    toReturn.name = "Holiday Lights";
    toReturn.nodeId = "photon.pixels.holiday-lights";
    toReturn.categories = {"Pixel"};
    toReturn.graphs = QByteArrayList{"bus", "surface", "routine"};
    return toReturn;
}

HolidayLightsNode::HolidayLightsNode() : keira::Node("photon.pixels.holiday-lights")
{
    setName("Holiday Lights");
    setIsAlwaysDirty(true);
}

void HolidayLightsNode::createParameters()
{
    m_pixelsParam = new PixelListParameter("pixels", "Pixels", {});
    addParameter(m_pixelsParam);

    m_paletteParam = new ColorPaletteParameter("palette", "Palette", ColorPalette{});
    addParameter(m_paletteParam);

    m_effectParam = new keira::OptionParameter("effect", "Effect", kEffectNames, Effect_Chase);
    addParameter(m_effectParam);

    m_bpmParam = new keira::DecimalParameter("bpm", "BPM", 120.0);
    m_bpmParam->setMinimum(0.0);
    m_bpmParam->setMaximum(400.0);
    addParameter(m_bpmParam);

    // Wire the DJ Connector's Beat and Beat Progress here to lock to the
    // music; with nothing connected the effect runs from BPM alone.
    m_beatParam = new keira::DecimalParameter("beat", "Beat", 0.0);
    addParameter(m_beatParam);
    m_beatProgressParam = new keira::DecimalParameter("beatProgress", "Beat Progress", 0.0);
    addParameter(m_beatProgressParam);

    m_speedParam = new keira::DecimalParameter("speed", "Speed", 1.0);
    m_speedParam->setMinimum(0.0);
    m_speedParam->setSoftRange(0.25, 4.0);
    addParameter(m_speedParam);

    m_sizeParam = new keira::DecimalParameter("size", "Size", 1.0);
    m_sizeParam->setMinimum(1.0);
    m_sizeParam->setSoftRange(1.0, 20.0);
    addParameter(m_sizeParam);

    m_smoothnessParam = new keira::DecimalParameter("smoothness", "Smoothness", 0.5);
    m_smoothnessParam->setMinimum(0.0);
    m_smoothnessParam->setMaximum(1.0);
    addParameter(m_smoothnessParam);

    m_densityParam = new keira::DecimalParameter("density", "Twinkle Density", 0.5);
    m_densityParam->setMinimum(0.0);
    m_densityParam->setMaximum(1.0);
    addParameter(m_densityParam);

    m_cycleParam = new keira::IntegerParameter("cycleBeats", "Combination Beats", 16);
    m_cycleParam->setMinimum(1);
    addParameter(m_cycleParam);

    m_reverseParam = new keira::BooleanParameter("reverse", "Reverse", false);
    addParameter(m_reverseParam);

    m_brightnessParam = new keira::DecimalParameter("brightness", "Brightness", 1.0);
    m_brightnessParam->setMinimum(0.0);
    m_brightnessParam->setMaximum(1.0);
    addParameter(m_brightnessParam);

    m_priorityParam = new keira::IntegerParameter("priority", "Priority", 0);
    addParameter(m_priorityParam);
}

void HolidayLightsNode::parameterWasModified(keira::Parameter *t_param)
{
    if(t_param == m_priorityParam)
    {
        setPriority(m_priorityParam->value().toInt());
        markDirty(keira::Dirty_Priority);
    }
}

QColor HolidayLightsNode::pixelColor(Effect t_effect, int t_index, int t_count, double t_beat, const Settings &s)
{
    const QVector<QColor> &p = s.palette;
    const int n = int(p.size());
    const int count = std::max(1, t_count);
    const int i = s.reverse ? count - 1 - t_index : t_index;
    const double size = std::max(1.0, s.size);
    const double band = i / size;                      // which colour band the pixel is in
    const QColor steady = p[wrap((long long)std::floor(band), n)];
    const int bandParity = int(std::floor(band)) & 1;

    switch(t_effect)
    {
    case Effect_Steady:
        return steady;

    case Effect_Chase:
    {
        // The pattern steps one band per beat, gliding between steps as
        // smoothness rises.
        const double step = std::floor(t_beat);
        const double x = band - step - stepBlend(t_beat, s.smoothness);
        return paletteAt(p, x, s.smoothness * 0.5);
    }

    case Effect_ColorWave:
        // Wide soft bands rolling along, one band per beat.
        return paletteAt(p, band / 4.0 - t_beat / 4.0, 1.0);

    case Effect_SlowFade:
    {
        // The whole strand breathes, once every two beats.
        const double level = 0.5 - 0.5 * std::cos(kTwoPi * t_beat / 2.0);
        return scaled(steady, std::pow(level, 1.0 + (1.0 - s.smoothness)));
    }

    case Effect_AlternatingFade:
    {
        const double w = 0.5 - 0.5 * std::cos(kTwoPi * t_beat / 2.0);
        return scaled(steady, bandParity ? w : 1.0 - w);
    }

    case Effect_ColorCycle:
    {
        // Every pixel the same colour, moving through the palette a beat at a time.
        const double step = std::floor(t_beat);
        const double t = stepBlend(t_beat, s.smoothness);
        return mix(p[wrap((long long)step, n)], p[wrap((long long)step + 1, n)], t);
    }

    case Effect_Twinkle:
    {
        // A dim steady glow, with each pixel sparkling up now and then at
        // its own rate and moment.
        const quint32 seed = quint32(t_index) * 2654435761u;
        const double period = 2.0 + 4.0 * hash01(seed ^ 0x9e3779b9u);   // beats between sparkles
        const double t = frac(t_beat / period + hash01(seed));
        const double width = 0.08 + 0.5 * s.density;
        const double spark = t < width ? std::sin(M_PI * t / width) : 0.0;
        const double base = 0.18;
        return scaled(steady, base + (1.0 - base) * spark * spark);
    }

    case Effect_Comet:
    {
        // One comet per palette colour, spread evenly, each crossing the
        // strand in eight beats with a tail `size` pixels long.
        const double tail = std::max(3.0, size * 4.0);
        const double span = count + tail;
        QColor out(Qt::black);
        double best = 0.0;
        for(int k = 0; k < n; ++k)
        {
            const double head = frac(t_beat / 8.0 + double(k) / n) * span;
            const double behind = head - i;            // pixels behind the head
            if(behind < 0.0 || behind > tail)
                continue;
            const double level = std::pow(1.0 - behind / tail, 1.5 + 2.0 * (1.0 - s.smoothness));
            if(level > best)
            {
                best = level;
                out = scaled(p[k], level);
            }
        }
        return out;
    }

    case Effect_Wipe:
    {
        // Each colour fills the strand from the start, one fill every four beats.
        const double fills = t_beat / 4.0;
        const long long k = (long long)std::floor(fills);
        const double edge = frac(fills) * (count + size);
        const double soft = 1.0 + s.smoothness * size * 3.0;
        const double t = smoothstep((edge - i) / soft);
        return mix(p[wrap(k, n)], p[wrap(k + 1, n)], t);
    }

    case Effect_Flash:
    {
        // Alternate bands flash on alternate beats, then fade out.
        const bool on = (long long)std::floor(t_beat) % 2 == bandParity;
        if(!on)
            return Qt::black;
        const double decay = std::pow(1.0 - frac(t_beat), 1.0 + 5.0 * (1.0 - s.smoothness));
        return scaled(steady, decay);
    }

    default:
        return steady;
    }
}

void HolidayLightsNode::evaluate(keira::EvaluationContext *t_context) const
{
    auto *context = static_cast<RoutineEvaluationContext*>(t_context);
    Project *project = photonApp->project();
    if(!project)
        return;

    const auto pixels = m_pixelsParam->value().value<QVector<PixelParameterData>>();
    if(pixels.isEmpty())
        return;

    // The beat: from the DJ Connector when it's wired in, otherwise run on by BPM.
    const double speed = m_speedParam->value().toDouble();
    double beat;
    if(m_beatParam->hasInput() || m_beatProgressParam->hasInput())
    {
        beat = (m_beatParam->value().toDouble() + m_beatProgressParam->value().toDouble()) * speed;
    }
    else
    {
        const double now = context->globalTime;
        const double dt = m_lastTime < 0.0 ? 0.0 : std::clamp(now - m_lastTime, 0.0, 0.5);
        m_lastTime = now;
        m_freeBeat += dt * m_bpmParam->value().toDouble() / 60.0 * speed;
        beat = m_freeBeat;
    }

    Settings settings;
    settings.palette = m_paletteParam->value().value<ColorPalette>();
    if(settings.palette.isEmpty())
        settings.palette = kDefaultPalette;
    settings.size = m_sizeParam->value().toDouble();
    settings.smoothness = std::clamp(m_smoothnessParam->value().toDouble(), 0.0, 1.0);
    settings.density = std::clamp(m_densityParam->value().toDouble(), 0.0, 1.0);
    settings.reverse = m_reverseParam->value().toBool();

    // Combination plays every other effect in turn, crossfading over a beat.
    Effect effect = Effect(std::clamp(m_effectParam->value().toInt(), 0, int(Effect_Count) - 1));
    Effect nextEffect = effect;
    double crossfade = 0.0;
    if(effect == Effect_Combination)
    {
        const int cycle = std::max(1, m_cycleParam->value().toInt());
        const int playable = int(Effect_Combination) - 1;   // all but Steady
        const long long section = (long long)std::floor(beat / cycle);
        effect = Effect(1 + wrap(section, playable));
        nextEffect = Effect(1 + wrap(section + 1, playable));
        crossfade = smoothstep(beat - (section + 1) * double(cycle) + 1.0);
    }

    const double level = std::clamp(m_brightnessParam->value().toDouble(), 0.0, 1.0);
    const double blend = context->strength;
    const int count = int(pixels.size());

    // Runs of the same owner reuse the last lookup, as in the Pixel Graph.
    QByteArray lastId;
    bool haveLast = false;
    Fixture *fixture = nullptr;
    const PixelSource *source = nullptr;
    for(int i = 0; i < count; ++i)
    {
        const auto &pixel = pixels[i];
        if(!haveLast || pixel.fixtureId != lastId)
        {
            haveLast = true;
            lastId = pixel.fixtureId;
            fixture = project->fixtures()->fixtureWithId(pixel.fixtureId);
            source = fixture ? nullptr : dynamic_cast<PixelSource*>(project->scene()->findObjectById(pixel.fixtureId));
        }
        if(!fixture && !source)
            continue;

        QColor color = pixelColor(effect, i, count, beat, settings);
        if(crossfade > 0.0)
            color = mix(color, pixelColor(nextEffect, i, count, beat, settings), crossfade);
        if(level < 1.0)
            color = scaled(color, level);

        if(fixture)
        {
            if(auto *cap = fixture->colorAtIndex(pixel.index))
                cap->setColor(color, context->dmxMatrix, blend);
        }
        else
            source->setPixelColor(pixel.index, color, context->dmxMatrix, blend);
    }
}

} // namespace photon
