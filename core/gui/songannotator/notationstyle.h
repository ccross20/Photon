#ifndef PHOTON_NOTATIONSTYLE_H
#define PHOTON_NOTATIONSTYLE_H

#include <QByteArray>
#include <QByteArrayList>
#include <QColor>
#include <QHash>
#include <QString>

// How song notation (SongSection / SongEvent) is drawn, shared by the
// sequence editor's notation lane and the song annotator.
namespace photon::notationstyle {

// Where a stem is playing ("vocals", "drums", "bass"), a span: drawn small,
// and hideable. ("-in" / "-out" moments are how older notation marked it.)
inline bool isStemPresence(const QByteArray &t_type)
{
    return t_type == "vocals" || t_type == "drums" || t_type == "bass"
           || t_type.endsWith("-in") || t_type.endsWith("-out");
}

// Instrument tags describe sections (see SongSection::instruments) rather
// than moments, so they aren't drawn with them.
inline bool isInstrument(const QByteArray &t_type)
{
    static const QByteArrayList kInstruments = {"guitar", "piano", "organ", "synth", "choir", "speech"};
    return kInstruments.contains(t_type);
}

// Notation that lasts a while (the vocals, a drum solo, a build) rather than
// happening at an instant (a drop, an impact), in the order the annotator
// lists their tracks. Sounds found by tagging (a horn, a guitar) last as long
// as they're heard.
inline const QByteArrayList &spanTypes()
{
    static const QByteArrayList kTypes = {
        "vocals", "drums", "bass", "build", "riser", "dropout", "pause", "drum-fill", "drum-roll",
        "drum-solo", "horn", "sax", "guitar", "piano", "organ", "synth", "choir", "clap", "crowd",
        "whistle", "scratch", "speech"
    };
    return kTypes;
}

// Instants, in the order the annotator lists their tracks.
inline const QByteArrayList &momentTypes()
{
    static const QByteArrayList kTypes = {"drop", "impact", "lift", "custom"};
    return kTypes;
}

inline bool isSpanType(const QByteArray &t_type)
{
    return spanTypes().contains(t_type);
}

inline QColor sectionColor(const QByteArray &t_type)
{
    static const QHash<QByteArray, QColor> kColors = {
        {"intro",        QColor(90, 110, 140)},
        {"outro",        QColor(90, 110, 140)},
        {"verse",        QColor(55, 105, 185)},
        {"pre-chorus",   QColor(40, 150, 150)},
        {"chorus",       QColor(220, 120, 40)},
        {"post-chorus",  QColor(200, 150, 50)},
        {"build",        QColor(195, 175, 45)},
        {"drop",         QColor(205, 55, 60)},
        {"breakdown",    QColor(120, 80, 170)},
        {"bridge",       QColor(70, 150, 85)},
        {"solo",         QColor(185, 70, 160)},
        {"instrumental", QColor(60, 160, 200)},
        {"pause",        QColor(70, 70, 75)},
    };
    return kColors.value(t_type, QColor(110, 110, 115));
}

inline QColor momentColor(const QByteArray &t_type)
{
    if(t_type == "drop" || t_type == "impact")
        return QColor(240, 70, 70);
    if(t_type == "build" || t_type == "riser" || t_type == "lift")
        return QColor(240, 210, 60);
    if(t_type == "dropout" || t_type == "pause")
        return QColor(170, 170, 180);
    if(t_type.startsWith("drum"))
        return QColor(255, 150, 60);
    if(t_type == "horn" || t_type == "sax")
        return QColor(240, 180, 90);
    if(t_type == "clap" || t_type == "crowd")
        return QColor(120, 220, 160);
    if(t_type.startsWith("vocal"))
        return QColor(230, 100, 190);
    if(t_type.startsWith("bass"))
        return QColor(80, 130, 230);
    return QColor(200, 200, 210);
}

inline QString displayName(const QByteArray &t_type)
{
    QString name = QString::fromUtf8(t_type);
    if(!name.isEmpty())
        name[0] = name[0].toUpper();
    return name;
}

} // namespace photon::notationstyle

#endif // PHOTON_NOTATIONSTYLE_H
