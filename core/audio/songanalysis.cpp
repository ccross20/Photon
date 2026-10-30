#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <QUuid>
#include <algorithm>
#include <cmath>
#include "songanalysis.h"
#include "songdata.h"
#include "settings/applicationsettings.h"

namespace photon {

namespace {

const char *kFormat = "photon-song-analysis";

// Band tracks the waveform overlay draws (see SequenceWaveformEditor). A
// song that already has features (a VirtualDJ capture's stems) doesn't get
// these added beside them, or the overlay would draw both sets at once.
const QByteArrayList kOverlayBands = {"low", "mid", "high"};

QString pythonFor(const QString &t_toolDir)
{
    return QDir(t_toolDir).filePath(".venv/bin/python");
}

} // namespace

// ---- Import ----------------------------------------------------------------

bool SongAnalysisImport::importFile(const QString &t_path, SongData &t_data, const Options &t_options, QString *t_error)
{
    QFile file(t_path);
    if(!file.open(QIODevice::ReadOnly))
    {
        if(t_error)
            *t_error = "Couldn't open " + t_path;
        return false;
    }
    return importJson(file.readAll(), t_data, t_options, t_error);
}

bool SongAnalysisImport::importJson(const QByteArray &t_json, SongData &t_data, const Options &t_options, QString *t_error)
{
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(t_json, &parseError);
    const QJsonObject root = doc.object();
    if(doc.isNull() || root.value("format").toString() != kFormat)
    {
        if(t_error)
            *t_error = doc.isNull() ? "Not valid JSON: " + parseError.errorString()
                                    : "Not a song analysis file.";
        return false;
    }

    const double duration = root.value("duration").toDouble();
    if(t_data.duration() <= 0.0 && duration > 0.0)
        t_data.setDuration(duration);
    if(t_data.source().isEmpty())
        t_data.setSource("analysis");
    if(t_data.sourcePath().isEmpty())
        t_data.setSourcePath(root.value("source").toString());

    // Beats. Bars are every beatsPerBar-th beat from some phase; BeatGrid
    // wants beats[0]'s position within its bar instead.
    const QJsonObject tempo = root.value("tempo").toObject();
    const double bpm = tempo.value("bpm").toDouble();
    const int perBar = std::max(1, tempo.value("beatsPerBar").toInt(4));
    if(t_data.bpm() <= 0.0 && bpm > 0.0)
        t_data.setBpm(bpm);

    QVector<double> beats;
    for(const auto &value : root.value("beats").toArray())
        beats.append(value.toDouble());
    if(!beats.isEmpty() && (t_data.beats().isEmpty() || t_options.replaceBeats))
    {
        BeatGrid &grid = t_data.beats();
        grid.setBeats(beats);
        grid.setBpm(bpm);
        grid.setBeatsPerBar(perBar);

        const QJsonArray bars = root.value("bars").toArray();
        int offset = 0;
        if(!bars.isEmpty())
        {
            const double firstBar = bars.first().toObject().value("start").toDouble();
            const auto nearest = std::min_element(beats.cbegin(), beats.cend(), [firstBar](double a, double b){
                return std::abs(a - firstBar) < std::abs(b - firstBar);
            });
            const int phase = int(nearest - beats.cbegin()) % perBar;
            offset = (perBar - phase) % perBar;
        }
        grid.setBarStartOffset(offset);
    }

    // Feature tracks.
    const QJsonObject features = root.value("features").toObject();
    const double rate = features.value("rate").toDouble();
    const bool hadFeatures = !t_data.features().isEmpty();
    if(rate > 0.0)
    {
        const QJsonObject tracks = features.value("tracks").toObject();
        for(auto it = tracks.constBegin(); it != tracks.constEnd(); ++it)
        {
            const QByteArray id = it.key().toUtf8();
            if(!t_options.replaceFeatures && (t_data.hasFeature(id) || (hadFeatures && kOverlayBands.contains(id))))
                continue;
            const QJsonArray values = it.value().toArray();
            QVector<float> samples;
            samples.reserve(values.size());
            for(const auto &value : values)
                samples.append(float(value.toDouble()));
            FeatureTrack &track = t_data.addFeature(id, rate);
            track.setName(it.key());
            track.setSamples(samples);
        }
    }

    // Notation.
    QVector<SongSection> sections;
    for(const auto &value : root.value("sections").toArray())
    {
        const QJsonObject obj = value.toObject();
        SongSection section;
        section.start = obj.value("start").toDouble();
        section.end = obj.value("end").toDouble();
        section.type = obj.value("type").toString().toUtf8();
        section.label = obj.value("label").toString();
        section.energy = float(obj.value("relativeEnergy").toDouble(obj.value("energy").toDouble()));
        for(const auto &instrument : obj.value("instruments").toArray())
            section.instruments.append(instrument.toString());
        section.note = obj.value("note").toString();
        if(section.end > section.start)
            sections.append(section);
    }
    t_data.setSections(sections);

    QVector<SongEvent> events;
    for(const auto &value : root.value("events").toArray())
    {
        const QJsonObject obj = value.toObject();
        SongEvent event;
        event.time = obj.value("time").toDouble();
        event.duration = std::max(0.0, obj.value("duration").toDouble());
        event.type = obj.value("type").toString().toUtf8();
        event.confidence = float(obj.value("confidence").toDouble(1.0));
        event.source = obj.value("source").toString("rules");
        if(event.source == "user")
            event.source.clear();
        event.note = obj.value("note").toString();
        if(!event.type.isEmpty())
            events.append(event);
    }
    t_data.setEvents(events);
    return true;
}

// ---- Export ----------------------------------------------------------------

QByteArray SongNotationExport::toJson(const SongData &t_data)
{
    QJsonArray sections;
    for(const SongSection &section : t_data.sections())
    {
        QJsonObject obj{{"start", section.start}, {"end", section.end},
                        {"type", QString::fromUtf8(section.type)}, {"label", section.label},
                        {"energy", double(section.energy)}};
        if(!section.instruments.isEmpty())
            obj.insert("instruments", QJsonArray::fromStringList(section.instruments));
        if(!section.note.isEmpty())
            obj.insert("note", section.note);
        sections.append(obj);
    }

    QJsonArray events;
    for(const SongEvent &event : t_data.events())
    {
        // An empty source is a moment added by hand.
        QJsonObject obj{{"time", event.time}, {"duration", event.duration},
                        {"type", QString::fromUtf8(event.type)},
                        {"confidence", double(event.confidence)},
                        {"source", event.source.isEmpty() ? QString("user") : event.source}};
        if(!event.note.isEmpty())
            obj.insert("note", event.note);
        events.append(obj);
    }

    QJsonObject root{{"format", kFormat}, {"version", 1}, {"annotated", true},
                     {"title", t_data.title()}, {"artist", t_data.artist()},
                     {"source", t_data.sourcePath()}, {"duration", t_data.duration()},
                     {"tempo", QJsonObject{{"bpm", t_data.bpm()}}},
                     {"sections", sections}, {"events", events}};
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

bool SongNotationExport::exportFile(const QString &t_path, const SongData &t_data, QString *t_error)
{
    QFile file(t_path);
    if(!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(toJson(t_data)) < 0)
    {
        if(t_error)
            *t_error = "Couldn't write " + t_path;
        return false;
    }
    return true;
}

// ---- Runner ----------------------------------------------------------------

SongAnalysisRunner::SongAnalysisRunner(QObject *t_parent) : QObject(t_parent)
{
}

SongAnalysisRunner::~SongAnalysisRunner()
{
    if(m_process)
    {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(2000);
    }
}

QString SongAnalysisRunner::toolProblem()
{
    const QString dir = ApplicationSettings::songAnalysisToolPath();
    if(dir.isEmpty() || !QFileInfo(dir).isDir())
        return "The song analysis tool folder isn't set. Set it in Settings > General.";
    if(!QFileInfo::exists(QDir(dir).filePath("analyze.py")))
        return "analyze.py isn't in " + dir + ".";
    if(!QFileInfo(pythonFor(dir)).isExecutable())
        return "The tool's Python environment is missing. In " + dir + " run:\n\n"
               "python3 -m venv .venv && .venv/bin/pip install -r requirements.txt";
    return {};
}

bool SongAnalysisRunner::isRunning() const
{
    return m_process != nullptr;
}

void SongAnalysisRunner::start(const QString &t_audioPath, const QString &t_outputPath)
{
    if(m_process)
        return;
    m_outputPath = t_outputPath;
    if(m_outputPath.isEmpty())
        m_outputPath = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                           .filePath("photon-analysis-" + QUuid::createUuid().toString(QUuid::WithoutBraces) + ".json");
    m_stemsOnly = false;
    run(t_audioPath, {"--out", m_outputPath});
}

void SongAnalysisRunner::separateStems(const QString &t_audioPath)
{
    if(m_process)
        return;
    m_outputPath.clear();
    m_stemsOnly = true;
    run(t_audioPath, {"--stems-only", "--save-stems", stemsDirFor(t_audioPath), "--no-tags"});
}

QString SongAnalysisRunner::stemsDirFor(const QString &t_audioPath)
{
    // Stems are big (around 100 MB a song) and can be made again, so they're
    // a cache rather than library data. Keyed by the file's path and size.
    const QFileInfo info(t_audioPath);
    const QByteArray key = QCryptographicHash::hash((info.absoluteFilePath() + "|" + QString::number(info.size())).toUtf8(),
                                                    QCryptographicHash::Sha1).toHex().left(12);
    return QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation))
        .filePath("stems/" + info.completeBaseName() + "-" + QString::fromLatin1(key));
}

QMap<QString, QString> SongAnalysisRunner::stemFilesFor(const QString &t_audioPath)
{
    QMap<QString, QString> files;
    const QDir dir(stemsDirFor(t_audioPath));
    for(const QString &name : {"drums", "bass", "vocals", "other"})
    {
        const QString path = dir.filePath(name + ".flac");
        if(QFileInfo(path).isFile())
            files.insert(name, path);
    }
    return files;
}

void SongAnalysisRunner::run(const QString &t_audioPath, const QStringList &t_arguments)
{
    if(const QString problem = toolProblem(); !problem.isEmpty())
    {
        emit finished(false, {}, problem);
        return;
    }
    if(!QFileInfo::exists(t_audioPath))
    {
        emit finished(false, {}, "Audio file not found: " + t_audioPath);
        return;
    }

    m_errorTail.clear();
    m_cancelled = false;

    const QString dir = ApplicationSettings::songAnalysisToolPath();
    m_process = new QProcess(this);
    m_process->setWorkingDirectory(dir);
    // The model downloads and tagger print to stdout; only stderr carries the
    // tool's own "[analyze] ..." status lines.
    m_process->setStandardOutputFile(QProcess::nullDevice());

    connect(m_process, &QProcess::readyReadStandardError, this, [this](){
        const QString text = QString::fromUtf8(m_process->readAllStandardError());
        for(QString line : text.split('\n', Qt::SkipEmptyParts))
        {
            line = line.trimmed();
            m_errorTail = (m_errorTail + "\n" + line).right(2000);
            if(line.startsWith("[analyze]"))
                emit progress(line.mid(9).trimmed());
        }
    });
    connect(m_process, &QProcess::finished, this, [this](int t_code, QProcess::ExitStatus t_status){
        processFinished(t_code, int(t_status));
    });
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError t_error){
        if(t_error == QProcess::FailedToStart)
            processFinished(-1, int(QProcess::CrashExit));
    });

    emit progress(m_stemsOnly ? "Separating stems..." : "Starting analysis...");
    m_process->start(pythonFor(dir), QStringList{QDir(dir).filePath("analyze.py"), t_audioPath} + t_arguments);
}

void SongAnalysisRunner::cancel()
{
    if(!m_process)
        return;
    m_cancelled = true;
    m_process->kill();
}

void SongAnalysisRunner::processFinished(int t_exitCode, int t_exitStatus)
{
    if(!m_process)
        return;
    m_process->deleteLater();
    m_process = nullptr;

    if(m_cancelled)
    {
        emit finished(false, {}, "Cancelled.");
        return;
    }
    if(t_exitStatus != QProcess::NormalExit || t_exitCode != 0 || (!m_stemsOnly && !QFileInfo::exists(m_outputPath)))
    {
        emit finished(false, {}, "The analysis failed:\n" + m_errorTail.trimmed().right(800));
        return;
    }
    emit finished(true, m_outputPath, {});
}

} // namespace photon
