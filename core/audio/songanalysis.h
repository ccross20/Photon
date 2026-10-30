#ifndef PHOTON_SONGANALYSIS_H
#define PHOTON_SONGANALYSIS_H

#include <QMap>
#include <QObject>
#include <QString>
#include "photon-global.h"

class QProcess;

namespace photon {

class SongData;

/**
 * Reads the JSON written by the song-analysis tool (tools/song-analysis/
 * analyze.py, format "photon-song-analysis") into a SongData.
 *
 * The notation (sections and events) always replaces what's there. Beats and
 * feature tracks are only filled in where the SongData has none, unless asked
 * to replace them: a song captured from VirtualDJ keeps VirtualDJ's beat grid
 * and stems, which its sequences were authored against, and gains the
 * analysis's extra tracks (drums, other, brightness, ...).
 */
class PHOTONCORE_EXPORT SongAnalysisImport
{
public:
    struct Options
    {
        bool replaceBeats = false;
        bool replaceFeatures = false;
    };

    static bool importFile(const QString &jsonPath, SongData &data, const Options &options, QString *error = nullptr);
    static bool importJson(const QByteArray &json, SongData &data, const Options &options, QString *error = nullptr);
};

/**
 * Writes a song's notation (sections and moments) in the analysis tool's JSON
 * format, marked "annotated". Hand-corrected songs exported this way are the
 * reference the tool's rules are tuned against, and read back with
 * SongAnalysisImport.
 */
class PHOTONCORE_EXPORT SongNotationExport
{
public:
    static QByteArray toJson(const SongData &data);
    static bool exportFile(const QString &path, const SongData &data, QString *error = nullptr);
};

/**
 * Runs the song-analysis tool on an audio file in the background. The tool's
 * folder comes from ApplicationSettings::songAnalysisToolPath(); it runs with
 * the Python in that folder's .venv.
 *
 * Analysis takes from ten seconds to a minute or so per song. progress() carries
 * the tool's status lines; finished() fires once, with the JSON's path on
 * success (written to outputPath, or a temporary file when none was given).
 */
class PHOTONCORE_EXPORT SongAnalysisRunner : public QObject
{
    Q_OBJECT
public:
    explicit SongAnalysisRunner(QObject *parent = nullptr);
    ~SongAnalysisRunner();

    // Why the tool can't run (missing folder, script or .venv), or empty when
    // it can.
    static QString toolProblem();

    bool isRunning() const;
    void start(const QString &audioPath, const QString &outputPath = QString());
    // Only separates the stems, into stemsDirFor(audioPath); finished() then
    // carries no JSON path.
    void separateStems(const QString &audioPath);
    void cancel();

    // Where an audio file's separated stems (drums, bass, vocals, other
    // .flac) are cached, and those that exist (name -> path), empty when the
    // stems haven't been separated.
    static QString stemsDirFor(const QString &audioPath);
    static QMap<QString, QString> stemFilesFor(const QString &audioPath);

signals:
    void progress(const QString &message);
    void finished(bool ok, const QString &jsonPath, const QString &error);

private:
    void run(const QString &audioPath, const QStringList &arguments);
    void processFinished(int exitCode, int exitStatus);

    QProcess *m_process = nullptr;
    QString m_outputPath;
    QString m_errorTail;   // last stderr lines, for the error message
    bool m_cancelled = false;
    bool m_stemsOnly = false;
};

} // namespace photon

#endif // PHOTON_SONGANALYSIS_H
