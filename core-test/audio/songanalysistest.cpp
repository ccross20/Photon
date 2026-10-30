#include <QCoreApplication>
#include <QDataStream>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QSignalSpy>
#include <QTest>
#include <cmath>
#include <memory>
#include "songanalysistest.h"
#include "audio/songanalysis.h"
#include "audio/songdata.h"
#include "audio/stemplayer.h"

namespace photon {

namespace {

// A small analysis file: 8 beats at 120 bpm with bars starting on the second
// beat, two sections, two events and two feature tracks.
QByteArray analysisJson()
{
    QJsonArray beats;
    for(int i = 0; i < 8; ++i)
        beats.append(0.5 + i * 0.5);
    QJsonObject bar1{{"index", 0}, {"start", 1.0}, {"end", 3.0}};
    QJsonObject bar2{{"index", 1}, {"start", 3.0}, {"end", 5.0}};

    QJsonObject verse{{"start", 1.0}, {"end", 3.0}, {"type", "verse"}, {"label", "A"},
                      {"energy", 0.4}, {"relativeEnergy", 0.2}, {"instruments", QJsonArray{"guitar"}}};
    QJsonObject chorus{{"start", 3.0}, {"end", 5.0}, {"type", "chorus"}, {"label", "B"},
                       {"energy", 0.6}, {"relativeEnergy", 1.0}};
    QJsonObject drop{{"type", "drop"}, {"time", 3.0}, {"duration", 0.0}, {"confidence", 0.9}};
    QJsonObject horn{{"type", "horn"}, {"time", 3.5}, {"duration", 2.0}, {"confidence", 0.4}, {"source", "panns:other"}};

    QJsonObject tracks{{"level", QJsonArray{0.1, 0.2, 0.3}}, {"drums", QJsonArray{0.0, 1.0, 0.5}},
                       {"low", QJsonArray{0.5, 0.5, 0.5}}};
    QJsonObject root{
        {"format", "photon-song-analysis"}, {"version", 1}, {"source", "/music/song.flac"},
        {"duration", 5.0}, {"tempo", QJsonObject{{"bpm", 120.0}, {"beatsPerBar", 4}}},
        {"beats", beats}, {"bars", QJsonArray{bar1, bar2}},
        {"sections", QJsonArray{chorus, verse}},   // out of order: import sorts
        {"events", QJsonArray{horn, drop}},
        {"features", QJsonObject{{"rate", 50}, {"tracks", tracks}}},
    };
    return QJsonDocument(root).toJson();
}

// A 16-bit stereo WAV of a sine at `level` (0..1), `seconds` long.
QString writeWav(const QString &t_path, double t_seconds, double t_level, int t_rate = 44100)
{
    const int frames = int(t_seconds * t_rate);
    QFile file(t_path);
    file.open(QIODevice::WriteOnly);
    QDataStream out(&file);
    out.setByteOrder(QDataStream::LittleEndian);
    const quint32 dataBytes = quint32(frames) * 4;
    file.write("RIFF");
    out << quint32(36 + dataBytes);
    file.write("WAVEfmt ");
    out << quint32(16) << quint16(1) << quint16(2) << quint32(t_rate) << quint32(t_rate * 4) << quint16(4) << quint16(16);
    file.write("data");
    out << dataBytes;
    for(int f = 0; f < frames; ++f)
    {
        const qint16 v = qint16(std::sin(f * 2.0 * M_PI * 220.0 / t_rate) * t_level * 32767.0);
        out << v << v;
    }
    return t_path;
}

// The test runner has no application object; decoding needs an event loop.
// The decoders and audio need an event loop, and the runner has no
// application. Each test that needs one makes it for itself: one left
// standing would be taken for Photon's own (see photonApp).
std::unique_ptr<QCoreApplication> ensureApp()
{
    if(QCoreApplication::instance())
        return {};
    static int argc = 1;
    static char name[] = "photon-core-test";
    static char *argv[] = {name, nullptr};
    return std::make_unique<QCoreApplication>(argc, argv);
}

} // namespace

SongAnalysisTest::SongAnalysisTest(QObject *t_parent) : QObject(t_parent)
{
}

void SongAnalysisTest::notationRoundTrip()
{
    SongData data;
    data.setTitle("Song");
    SongSection section;
    section.start = 1.0;
    section.end = 9.5;
    section.type = "chorus";
    section.label = "B";
    section.energy = 0.75f;
    section.instruments = {"organ"};
    section.note = "big";
    data.setSections({section});
    SongEvent event;
    event.time = 4.0;
    event.duration = 1.5;
    event.type = "horn";
    event.confidence = 0.5f;
    event.source = "panns:mix";
    event.note = "blast";
    data.setEvents({event});

    QTemporaryDir dir;
    const QString path = dir.filePath("song.song");
    QVERIFY(data.save(path));
    SongData loaded;
    QVERIFY(loaded.load(path));

    QCOMPARE(loaded.title(), QString("Song"));
    QCOMPARE(loaded.sections().size(), 1);
    const SongSection &s = loaded.sections().first();
    QCOMPARE(s.start, 1.0);
    QCOMPARE(s.end, 9.5);
    QCOMPARE(s.type, QByteArray("chorus"));
    QCOMPARE(s.label, QString("B"));
    QCOMPARE(s.energy, 0.75f);
    QCOMPARE(s.instruments, QStringList{"organ"});
    QCOMPARE(s.note, QString("big"));
    QCOMPARE(loaded.events().size(), 1);
    const SongEvent &e = loaded.events().first();
    QCOMPARE(e.time, 4.0);
    QCOMPARE(e.duration, 1.5);
    QCOMPARE(e.type, QByteArray("horn"));
    QCOMPARE(e.confidence, 0.5f);
    QCOMPARE(e.source, QString("panns:mix"));
    QCOMPARE(e.note, QString("blast"));
}

void SongAnalysisTest::readsVersion1()
{
    // A version 1 payload is the v2 one minus the notation counts at the end.
    SongData data;
    data.setTitle("Old");
    data.beats().setBeats({0.5, 1.0});
    QByteArray blob;
    {
        QDataStream out(&blob, QIODevice::WriteOnly);
        data.write(out);
    }
    blob.chop(2 * int(sizeof(quint32)));   // the empty section and event counts

    SongData loaded;
    QDataStream in(blob);
    loaded.read(in, 1);
    QCOMPARE(in.status(), QDataStream::Ok);
    QCOMPARE(loaded.title(), QString("Old"));
    QCOMPARE(loaded.beats().count(), 2);
    QVERIFY(!loaded.hasNotation());
}

void SongAnalysisTest::importsAnalysis()
{
    SongData data;
    QString error;
    QVERIFY2(SongAnalysisImport::importJson(analysisJson(), data, {}, &error), qPrintable(error));

    QCOMPARE(data.duration(), 5.0);
    QCOMPARE(data.sourcePath(), QString("/music/song.flac"));
    QCOMPARE(data.beats().count(), 8);
    QCOMPARE(data.beats().bpm(), 120.0);
    // Bars start on beats[1], so beats[0] is the bar's 4th beat (position 3).
    QCOMPARE(data.beats().barStartOffset(), 3);
    QVERIFY(data.hasFeature("drums"));
    QVERIFY(data.hasFeature("low"));
    QCOMPARE(data.feature("level")->sampleRate(), 50.0);
    QCOMPARE(data.feature("level")->sampleCount(), 3);

    QCOMPARE(data.sections().size(), 2);
    QCOMPARE(data.sections()[0].type, QByteArray("verse"));
    QCOMPARE(data.sections()[0].energy, 0.2f);   // the relative energy
    QCOMPARE(data.sections()[0].instruments, QStringList{"guitar"});
    QCOMPARE(data.sections()[1].type, QByteArray("chorus"));
    QCOMPARE(data.sectionIndexAt(3.5), 1);

    QCOMPARE(data.events().size(), 2);
    QCOMPARE(data.events()[0].type, QByteArray("drop"));
    QCOMPARE(data.events()[0].source, QString("rules"));
    QCOMPARE(data.events()[1].type, QByteArray("horn"));
    QCOMPARE(data.events()[1].duration, 2.0);
}

void SongAnalysisTest::keepsExistingBeatsAndStems()
{
    // A VirtualDJ capture: its own grid and stems stay; the analysis adds what
    // it lacks, except the band tracks the overlay would draw beside the stems.
    SongData data;
    data.beats().setBeats({0.1, 0.6});
    data.beats().setBpm(118.0);
    data.addFeature("drums", 20.0).setSamples({0.9f});

    SongAnalysisImport::importJson(analysisJson(), data, {});
    QCOMPARE(data.beats().count(), 2);
    QCOMPARE(data.beats().bpm(), 118.0);
    QCOMPARE(data.feature("drums")->sampleRate(), 20.0);
    QVERIFY(data.hasFeature("level"));
    QVERIFY(!data.hasFeature("low"));
    QCOMPARE(data.sections().size(), 2);

    SongAnalysisImport::Options replace;
    replace.replaceBeats = replace.replaceFeatures = true;
    SongAnalysisImport::importJson(analysisJson(), data, replace);
    QCOMPARE(data.beats().count(), 8);
    QCOMPARE(data.feature("drums")->sampleRate(), 50.0);
    QVERIFY(data.hasFeature("low"));
}

void SongAnalysisTest::rejectsOtherJson()
{
    SongData data;
    QString error;
    QVERIFY(!SongAnalysisImport::importJson("{\"format\": \"something-else\"}", data, {}, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!SongAnalysisImport::importJson("not json", data, {}, &error));
    QVERIFY(data.isEmpty());
}

void SongAnalysisTest::exportRoundTrip()
{
    SongData data;
    data.setDuration(120.0);
    SongSection section;
    section.start = 0.0;
    section.end = 30.0;
    section.type = "verse";
    section.label = "A";
    section.note = "quiet";
    data.setSections({section});
    SongEvent found;
    found.time = 12.5;
    found.type = "impact";
    found.confidence = 0.7f;
    found.source = "rules";
    SongEvent added;
    added.time = 20.0;
    added.duration = 8.0;
    added.type = "vocals";
    added.note = "pickup";
    data.setEvents({found, added});

    SongData back;
    QVERIFY(SongAnalysisImport::importJson(SongNotationExport::toJson(data), back, {}));
    QCOMPARE(back.sections().size(), 1);
    QCOMPARE(back.sections()[0].type, QByteArray("verse"));
    QCOMPARE(back.sections()[0].note, QString("quiet"));
    QCOMPARE(back.events().size(), 2);
    QCOMPARE(back.events()[0].source, QString("rules"));
    QCOMPARE(back.events()[1].type, QByteArray("vocals"));
    QCOMPARE(back.events()[1].duration, 8.0);
    QVERIFY(back.events()[1].source.isEmpty());   // hand-added stays hand-added
    QCOMPARE(back.events()[1].note, QString("pickup"));
}

void SongAnalysisTest::mergesStemChanges()
{
    // Older notation: stems coming and going as in/out moments.
    const auto change = [](const char *t_type, double t_time, double t_duration = 0.0){
        SongEvent event;
        event.type = t_type;
        event.time = t_time;
        event.duration = t_duration;
        return event;
    };
    SongData data;
    data.setDuration(100.0);
    data.setEvents({
        change("drums-out", 10.0),                // there from the start
        change("drums-in", 20.0, 30.0),           // moved out, below, wins over its duration
        change("drums-out", 40.0),
        change("vocal-in", 5.0, 15.0),            // no out: its own duration
        change("bass-in", 60.0),                  // no out, no duration: to the end
        change("impact", 30.0),
    });
    const QVector<SongEvent> &events = data.events();
    QCOMPARE(events.size(), 5);
    const auto find = [&](const char *t_type, double t_time) -> const SongEvent * {
        for(const SongEvent &event : events)
            if(event.type == t_type && qFuzzyCompare(event.time + 1.0, t_time + 1.0))
                return &event;
        return nullptr;
    };
    QVERIFY(find("drums", 0.0) && find("drums", 0.0)->duration == 10.0);
    QVERIFY(find("drums", 20.0) && find("drums", 20.0)->duration == 20.0);
    QVERIFY(find("vocals", 5.0) && find("vocals", 5.0)->duration == 15.0);
    QVERIFY(find("bass", 60.0) && find("bass", 60.0)->duration == 40.0);
    QVERIFY(find("impact", 30.0));
    for(int i = 1; i < events.size(); ++i)
        QVERIFY(events[i - 1].time <= events[i].time);
}

void SongAnalysisTest::stemPlayerMixesStems()
{
    const auto app = ensureApp();
    QTemporaryDir dir;
    StemPlayer player;
    QSignalSpy loaded(&player, &StemPlayer::loaded);
    player.load({{"mix", writeWav(dir.filePath("mix.wav"), 2.0, 0.8)},
                 {"drums", writeWav(dir.filePath("drums.wav"), 2.0, 0.4)},
                 {"vocals", writeWav(dir.filePath("vocals.wav"), 2.0, 0.2, 48000)}});
    QVERIFY(loaded.wait(10000));
    QCOMPARE(player.trackCount(), 3);
    QCOMPARE(player.trackIndex("vocals"), 2);
    QVERIFY(std::abs(player.duration() - 2.0) < 0.05);

    // Each track's peaks are scaled to its own loudest, so all reach ~1.
    float low = 0, high = 0;
    QVERIFY(player.peaks(2, 0.5, 1.0, low, high));   // resampled from 48 kHz
    QVERIFY(high > 0.9f && low < -0.9f);
    QVERIFY(!player.peaks(1, 3.0, 4.0, low, high));

    // Everything audible plays the original mix; a mute switches to the stems.
    QVERIFY(player.isAudible(0));
    player.setMuted(1, true);
    QVERIFY(!player.isAudible(0));
    QVERIFY(!player.isAudible(1));
    QVERIFY(player.isAudible(2));
    player.setMuted(1, false);
    player.setSolo(1, true);
    QVERIFY(player.isAudible(1));
    QVERIFY(!player.isAudible(2));
    QVERIFY(!player.isAudible(0));

    player.seek(1.25);
    QVERIFY(std::abs(player.position() - 1.25) < 1e-3);
}

void SongAnalysisTest::stemPlayerDecodesSongFiles()
{
    // A real song and its stems (MP3 + FLAC), when pointed at one:
    // PHOTON_TEST_SONG=song.mp3 PHOTON_TEST_STEMS=dir-with-flacs
    const QString song = qEnvironmentVariable("PHOTON_TEST_SONG");
    const QString stems = qEnvironmentVariable("PHOTON_TEST_STEMS");
    if(song.isEmpty() || stems.isEmpty())
        QSKIP("PHOTON_TEST_SONG / PHOTON_TEST_STEMS not set");
    const auto app = ensureApp();
    StemPlayer player;
    QSignalSpy loaded(&player, &StemPlayer::loaded);
    QSignalSpy failed(&player, &StemPlayer::loadFailed);
    player.load({{"mix", song}, {"drums", stems + "/drums.flac"}, {"vocals", stems + "/vocals.flac"}});
    QVERIFY(loaded.wait(60000));
    QCOMPARE(failed.count(), 0);
    QCOMPARE(player.trackCount(), 3);
    qInfo() << "duration" << player.duration();
    float low = 0, high = 0;
    // Drums are in at 70 s in the test song, out in the dropout at 60.6 s.
    QVERIFY(player.peaks(1, 70.0, 71.0, low, high));
    qInfo() << "drums 70-71 s" << low << high;
    QVERIFY(high > 0.05f);
}

} // namespace photon
