#ifndef PHOTON_SONGANALYSISDIALOG_H
#define PHOTON_SONGANALYSISDIALOG_H

#include <QDialog>
#include "audio/songanalysis.h"
#include "photon-global.h"

class QCheckBox;
class QLabel;
class QProgressBar;
class QPushButton;

namespace photon {

class SongData;

// Runs the song-analysis tool on one audio file: a short options step (what
// to replace when the song already has analysis), then progress with Cancel.
// Accepted once the analysis JSON exists; jsonPath() and options() then say
// where it is and how to import it (see SongAnalysisImport).
class PHOTONCORE_EXPORT SongAnalysisDialog : public QDialog
{
    Q_OBJECT
public:
    SongAnalysisDialog(const QString &audioPath, const SongData &existing, QWidget *parent = nullptr);

    QString jsonPath() const { return m_jsonPath; }
    SongAnalysisImport::Options options() const;

    // The audio file to analyse for a song: its source path when that file
    // exists, else one the user picks. Empty when cancelled.
    static QString audioFileFor(const SongData &, QWidget *parent);

    // Keeps the analysis JSON in the song library (analysis/<trackKey>.json),
    // where the show designer can read its per-bar summary later. Returns the
    // kept file's path, or the original path when there's no open library.
    static QString keepInLibrary(const QString &jsonPath, const QByteArray &trackKey);

    // Imports into a library song's stored SongData and into every open
    // sequence linked to it (whose copy would otherwise overwrite the stored
    // one on its next save). Returns false with an error on a bad file.
    static bool applyToLibrarySong(qint64 songId, const QString &jsonPath,
                                   const SongAnalysisImport::Options &, QString *error);

private:
    void startClicked();
    void runnerFinished(bool ok, const QString &jsonPath, const QString &error);
    void reject() override;

    QString m_audioPath;
    QString m_jsonPath;
    SongAnalysisRunner *m_runner = nullptr;
    QCheckBox *m_replaceBeats = nullptr;
    QCheckBox *m_replaceFeatures = nullptr;
    QLabel *m_status = nullptr;
    QProgressBar *m_progress = nullptr;
    QPushButton *m_startButton = nullptr;
};

} // namespace photon

#endif // PHOTON_SONGANALYSISDIALOG_H
