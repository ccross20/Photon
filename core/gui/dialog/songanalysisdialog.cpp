#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>
#include "songanalysisdialog.h"
#include "audio/songdata.h"
#include "library/songlibrary.h"
#include "photoncore.h"
#include "sequence/sequence.h"
#include "sequence/sequencecollection.h"

namespace photon {

SongAnalysisDialog::SongAnalysisDialog(const QString &t_audioPath, const SongData &t_existing, QWidget *t_parent)
    : QDialog(t_parent), m_audioPath(t_audioPath)
{
    setWindowTitle("Analyze Song");
    setMinimumWidth(420);

    auto *layout = new QVBoxLayout(this);
    auto *fileLabel = new QLabel(QFileInfo(t_audioPath).fileName());
    fileLabel->setWordWrap(true);
    QFont bold = fileLabel->font();
    bold.setBold(true);
    fileLabel->setFont(bold);
    layout->addWidget(fileLabel);

    auto *about = new QLabel("Finds the beats, bars, sections and moments (drops, builds, stops, "
                             "instruments) of the song. Any existing notation is replaced.");
    about->setWordWrap(true);
    layout->addWidget(about);

    // A VirtualDJ capture's beat grid and stems are what its sequences were
    // built against, so they're kept unless asked otherwise.
    m_replaceBeats = new QCheckBox("Replace the existing beat grid");
    m_replaceBeats->setVisible(!t_existing.beats().isEmpty());
    layout->addWidget(m_replaceBeats);
    m_replaceFeatures = new QCheckBox("Replace existing feature tracks");
    m_replaceFeatures->setVisible(!t_existing.features().isEmpty());
    layout->addWidget(m_replaceFeatures);

    m_status = new QLabel;
    m_status->setWordWrap(true);
    m_status->setVisible(false);
    layout->addWidget(m_status);

    m_progress = new QProgressBar;
    m_progress->setRange(0, 0);
    m_progress->setTextVisible(false);
    m_progress->setVisible(false);
    layout->addWidget(m_progress);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    m_startButton = buttons->addButton("Analyze", QDialogButtonBox::AcceptRole);
    m_startButton->setDefault(true);
    connect(m_startButton, &QPushButton::clicked, this, &SongAnalysisDialog::startClicked);
    connect(buttons, &QDialogButtonBox::rejected, this, &SongAnalysisDialog::reject);
    layout->addWidget(buttons);

    m_runner = new SongAnalysisRunner(this);
    connect(m_runner, &SongAnalysisRunner::progress, m_status, &QLabel::setText);
    connect(m_runner, &SongAnalysisRunner::finished, this, &SongAnalysisDialog::runnerFinished);
}

SongAnalysisImport::Options SongAnalysisDialog::options() const
{
    SongAnalysisImport::Options options;
    options.replaceBeats = m_replaceBeats->isChecked();
    options.replaceFeatures = m_replaceFeatures->isChecked();
    return options;
}

void SongAnalysisDialog::startClicked()
{
    m_startButton->setEnabled(false);
    m_replaceBeats->setEnabled(false);
    m_replaceFeatures->setEnabled(false);
    m_status->setVisible(true);
    m_progress->setVisible(true);
    m_runner->start(m_audioPath);
}

void SongAnalysisDialog::runnerFinished(bool t_ok, const QString &t_jsonPath, const QString &t_error)
{
    if(t_ok)
    {
        m_jsonPath = t_jsonPath;
        accept();
        return;
    }

    m_progress->setVisible(false);
    if(t_error != "Cancelled.")
        QMessageBox::warning(this, "Analyze Song", t_error);
    QDialog::reject();
}

void SongAnalysisDialog::reject()
{
    // Cancel stops the tool; runnerFinished() then closes the dialog.
    if(m_runner->isRunning())
    {
        m_status->setText("Cancelling...");
        m_runner->cancel();
        return;
    }
    QDialog::reject();
}

QString SongAnalysisDialog::audioFileFor(const SongData &t_data, QWidget *t_parent)
{
    if(!t_data.sourcePath().isEmpty() && QFileInfo(t_data.sourcePath()).isFile())
        return t_data.sourcePath();
    return QFileDialog::getOpenFileName(t_parent, "Choose the Song's Audio File",
                                        QDir::homePath() + "/Music",
                                        "Audio (*.mp3 *.flac *.wav *.aif *.aiff *.ogg *.m4a)");
}

QString SongAnalysisDialog::keepInLibrary(const QString &t_jsonPath, const QByteArray &t_trackKey)
{
    SongLibrary *library = photonApp->songLibrary();
    if(!library || !library->isOpen() || t_trackKey.isEmpty())
        return t_jsonPath;

    QDir dir(library->libraryPath());
    dir.mkpath("analysis");
    const QString kept = dir.filePath("analysis/" + QString::fromLatin1(t_trackKey) + ".json");
    if(QFileInfo(kept) == QFileInfo(t_jsonPath))
        return kept;
    QFile::remove(kept);
    if(!QFile::copy(t_jsonPath, kept))
        return t_jsonPath;
    QFile::remove(t_jsonPath);
    return kept;
}

bool SongAnalysisDialog::applyToLibrarySong(qint64 t_songId, const QString &t_jsonPath,
                                            const SongAnalysisImport::Options &t_options, QString *t_error)
{
    SongLibrary *library = photonApp->songLibrary();
    SongLibraryEntry *song = library ? library->findSongById(t_songId) : nullptr;
    if(!song)
    {
        if(t_error)
            *t_error = "The song is no longer in the library.";
        return false;
    }

    SongData data = library->songDataFor(*song);
    if(!SongAnalysisImport::importFile(t_jsonPath, data, t_options, t_error))
        return false;
    library->saveSongData(*song, data);

    for(Sequence *sequence : photonApp->sequences()->sequences())
    {
        SongLibraryEntry *linked = library->findSongBySequencePath(sequence->filePath());
        if(!linked || linked->id != t_songId)
            continue;
        SongAnalysisImport::importFile(t_jsonPath, *sequence->songData(), t_options);
        emit sequence->songDataChanged();
    }
    return true;
}

} // namespace photon
