#ifndef PHOTON_SONGANNOTATORWINDOW_H
#define PHOTON_SONGANNOTATORWINDOW_H

#include <QPointer>
#include <functional>
#include <QWidget>
#include "audio/songdata.h"
#include "photon-global.h"

class QAction;
class QComboBox;
class QLabel;
class QToolButton;

namespace photon {

class Sequence;
class SongAnalysisRunner;
class SongAnnotationView;
class StemPlayer;

/**
 * A window for annotating a song: its stems' waveforms (each can be muted or
 * soloed while it plays), the beat grid, and lanes of sections, moments and
 * spans to place and correct. Works on a copy of the song's notation; Save
 * writes it back to the song (the library's copy and every open sequence of
 * it) and keeps a reference copy beside the analysis tool, which is tuned
 * against hand-annotated songs.
 */
class PHOTONCORE_EXPORT SongAnnotatorWindow : public QWidget
{
    Q_OBJECT
public:
    // Opens the annotator for a library song, or a sequence's song (its
    // library song when it has one), raising the window when it's already
    // open.
    static SongAnnotatorWindow *openForSong(qint64 songId, QWidget *parent = nullptr);
    static SongAnnotatorWindow *openForSequence(Sequence *sequence, QWidget *parent = nullptr);

    ~SongAnnotatorWindow();

protected:
    void closeEvent(QCloseEvent *) override;

private:
    explicit SongAnnotatorWindow(QWidget *parent);
    void setSong(const SongData &data, const QString &title);
    void chooseAudio();
    void loadAudio();
    void separateStems();
    bool save();
    void setModified(bool modified);
    void updateTime();
    void updateTitle();
    void updateStemsButton();
    QAction *addShortcut(const QKeySequence &key, const std::function<void()> &handler);

    SongData m_data;
    QString m_title;
    QString m_key;               // which song, for raising an open window
    qint64 m_songId = -1;
    QPointer<Sequence> m_sequence;
    QString m_audioPath;
    bool m_modified = false;

    SongAnnotationView *m_view = nullptr;
    StemPlayer *m_player = nullptr;
    SongAnalysisRunner *m_runner = nullptr;

    QAction *m_playAction = nullptr;
    QAction *m_undoAction = nullptr;
    QAction *m_redoAction = nullptr;
    QLabel *m_timeLabel = nullptr;
    QLabel *m_status = nullptr;
    QComboBox *m_snapCombo = nullptr;
    QToolButton *m_stemsButton = nullptr;
    QToolButton *m_audioButton = nullptr;
};

} // namespace photon

#endif // PHOTON_SONGANNOTATORWINDOW_H
