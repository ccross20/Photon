#include <QAction>
#include <QActionGroup>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHash>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QStyle>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <cmath>
#include "songannotatorwindow.h"
#include "songannotationview.h"
#include "notationstyle.h"
#include "audio/songanalysis.h"
#include "audio/stemplayer.h"
#include "gui/dialog/songanalysisdialog.h"
#include "library/songlibrary.h"
#include "photoncore.h"
#include "sequence/sequence.h"
#include "sequence/sequencecollection.h"
#include "settings/applicationsettings.h"

namespace photon {

using namespace notationstyle;

namespace {

// One window per song.
QHash<QString, QPointer<SongAnnotatorWindow>> &openWindows()
{
    static QHash<QString, QPointer<SongAnnotatorWindow>> windows;
    return windows;
}

const QStringList kStemOrder = {"drums", "bass", "vocals", "other"};

QString formatTime(double t_seconds)
{
    const double t = std::max(0.0, t_seconds);
    const int total = int(std::floor(t));
    return QString("%1:%2.%3").arg(total / 60).arg(total % 60, 2, 10, QChar('0')).arg(int((t - total) * 10));
}

} // namespace

// ---- Opening ---------------------------------------------------------------

SongAnnotatorWindow *SongAnnotatorWindow::openForSong(qint64 t_songId, QWidget *t_parent)
{
    const QString key = QString("song:%1").arg(t_songId);
    if(SongAnnotatorWindow *open = openWindows().value(key))
    {
        open->show();
        open->raise();
        open->activateWindow();
        return open;
    }

    SongLibrary *library = photonApp->songLibrary();
    SongLibraryEntry *song = library ? library->findSongById(t_songId) : nullptr;
    if(!song)
        return nullptr;
    SongData data = library->songDataFor(*song);
    // A VirtualDJ capture leaves the SongData's own path blank; the catalog
    // keeps the path VirtualDJ reported.
    if(data.sourcePath().isEmpty() || !QFileInfo(data.sourcePath()).isFile())
        data.setSourcePath(song->sourcePath);

    auto *window = new SongAnnotatorWindow(t_parent);
    window->m_key = key;
    window->m_songId = t_songId;
    openWindows().insert(key, window);
    window->setSong(data, song->artist.isEmpty() ? song->title : song->artist + " - " + song->title);
    return window;
}

SongAnnotatorWindow *SongAnnotatorWindow::openForSequence(Sequence *t_sequence, QWidget *t_parent)
{
    if(!t_sequence)
        return nullptr;
    if(SongLibrary *library = photonApp->songLibrary(); library && library->isOpen() && !t_sequence->filePath().isEmpty())
        if(SongLibraryEntry *song = library->findSongBySequencePath(t_sequence->filePath()))
            return openForSong(song->id, t_parent);

    const QString key = QString("sequence:%1").arg(quintptr(t_sequence));
    if(SongAnnotatorWindow *open = openWindows().value(key))
    {
        open->show();
        open->raise();
        open->activateWindow();
        return open;
    }
    auto *window = new SongAnnotatorWindow(t_parent);
    window->m_key = key;
    window->m_sequence = t_sequence;
    openWindows().insert(key, window);
    const SongData &data = *t_sequence->songData();
    QString title = data.title().isEmpty() ? t_sequence->name() : data.title();
    if(!data.artist().isEmpty())
        title = data.artist() + " - " + title;
    window->setSong(data, title);
    return window;
}

// ---- Construction ----------------------------------------------------------

SongAnnotatorWindow::SongAnnotatorWindow(QWidget *t_parent) : QWidget(t_parent, Qt::Window)
{
    setAttribute(Qt::WA_DeleteOnClose);
    resize(1400, 820);

    m_player = new StemPlayer(this);
    m_runner = new SongAnalysisRunner(this);
    m_view = new SongAnnotationView;
    m_view->setPlayer(m_player);

    auto *toolbar = new QToolBar;
    toolbar->setIconSize(QSize(18, 18));
    toolbar->setToolButtonStyle(Qt::ToolButtonIconOnly);

    m_playAction = toolbar->addAction(style()->standardIcon(QStyle::SP_MediaPlay), "Play (Space)", m_player, &StemPlayer::togglePlay);
    toolbar->addAction(style()->standardIcon(QStyle::SP_MediaSkipBackward), "To Start (Home)", this, [this](){
        m_player->seek(0.0);
        m_view->update();
    });
    m_timeLabel = new QLabel;
    m_timeLabel->setMinimumWidth(150);
    QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    m_timeLabel->setFont(mono);
    m_timeLabel->setContentsMargins(8, 0, 8, 0);
    toolbar->addWidget(m_timeLabel);
    toolbar->addSeparator();

    // Combos never take focus, so Space and the other keys stay with the
    // annotator.
    const auto combo = [toolbar](const QString &label, QComboBox *box){
        auto *text = new QLabel(label);
        text->setContentsMargins(6, 0, 4, 0);
        toolbar->addWidget(text);
        box->setFocusPolicy(Qt::NoFocus);
        toolbar->addWidget(box);
    };
    m_snapCombo = new QComboBox;
    m_snapCombo->addItem("Beat", int(SongAnnotationView::Snap::Beat));
    m_snapCombo->addItem("Bar", int(SongAnnotationView::Snap::Bar));
    m_snapCombo->addItem("Off", int(SongAnnotationView::Snap::Off));
    m_snapCombo->setToolTip("What moments and spans snap to (hold Alt while dragging for no snap)");
    combo("Snap", m_snapCombo);
    connect(m_snapCombo, &QComboBox::currentIndexChanged, this, [this](){
        m_view->setSnap(SongAnnotationView::Snap(m_snapCombo->currentData().toInt()));
    });

    // Tools: select (and move) moments and spans, or paint them on.
    auto *tools = new QActionGroup(this);
    QAction *selectTool = toolbar->addAction("Select");
    QAction *paintTool = toolbar->addAction("Paint");
    selectTool->setToolTip("Select, move and resize moments and spans (V)");
    paintTool->setToolTip("Click or drag along a track to add to it; Shift-drag erases (P)");
    for(QAction *action : {selectTool, paintTool})
    {
        action->setCheckable(true);
        tools->addAction(action);
    }
    selectTool->setChecked(true);
    connect(selectTool, &QAction::triggered, this, [this](){ m_view->setTool(SongAnnotationView::Tool::Select); });
    connect(paintTool, &QAction::triggered, this, [this](){ m_view->setTool(SongAnnotationView::Tool::Paint); });
    connect(m_view, &SongAnnotationView::toolChanged, this, [selectTool, paintTool](SongAnnotationView::Tool t_tool){
        (t_tool == SongAnnotationView::Tool::Paint ? paintTool : selectTool)->setChecked(true);
    });
    toolbar->addSeparator();

    // Lanes to show.
    auto *lanesButton = new QToolButton;
    lanesButton->setText("Lanes");
    lanesButton->setPopupMode(QToolButton::InstantPopup);
    lanesButton->setFocusPolicy(Qt::NoFocus);
    auto *lanesMenu = new QMenu(lanesButton);
    for(const QString &lane : m_view->laneNames())
    {
        QAction *action = lanesMenu->addAction(displayName(lane.toUtf8()));
        action->setCheckable(true);
        action->setChecked(m_view->isLaneVisible(lane));
        connect(action, &QAction::toggled, this, [this, lane](bool t_on){ m_view->setLaneVisible(lane, t_on); });
    }
    lanesButton->setMenu(lanesMenu);
    toolbar->addWidget(lanesButton);

    // Tracks to show, a moment or span type each; built as it opens, since
    // the song's own types join the list.
    auto *tracksButton = new QToolButton;
    tracksButton->setText("Tracks");
    tracksButton->setPopupMode(QToolButton::InstantPopup);
    tracksButton->setFocusPolicy(Qt::NoFocus);
    auto *tracksMenu = new QMenu(tracksButton);
    connect(tracksMenu, &QMenu::aboutToShow, this, [this, tracksMenu](){
        tracksMenu->clear();
        const QByteArrayList types = m_view->trackTypes();
        for(const bool spans : {false, true})
        {
            tracksMenu->addSection(spans ? "Spans" : "Moments");
            for(const QByteArray &type : types)
            {
                if(m_view->isSpanTrack(type) != spans)
                    continue;
                QAction *action = tracksMenu->addAction(displayName(type));
                action->setCheckable(true);
                action->setChecked(m_view->isTrackVisible(type));
                connect(action, &QAction::toggled, this, [this, type](bool t_on){ m_view->setTrackVisible(type, t_on); });
            }
        }
        tracksMenu->addSeparator();
        tracksMenu->addAction("Show Used", m_view, &SongAnnotationView::showUsedTracks);
        tracksMenu->addAction("Show All", m_view, &SongAnnotationView::showAllTracks);
    });
    tracksButton->setMenu(tracksMenu);
    toolbar->addWidget(tracksButton);
    toolbar->addSeparator();

    toolbar->addAction("Fit", m_view, &SongAnnotationView::zoomToFit)->setToolTip("Zoom to fit the song (F)");

    m_audioButton = new QToolButton;
    m_audioButton->setText("Choose Audio...");
    m_audioButton->setToolTip("This song has no local audio file; pick one to hear and see it");
    m_audioButton->setFocusPolicy(Qt::NoFocus);
    connect(m_audioButton, &QToolButton::clicked, this, &SongAnnotatorWindow::chooseAudio);
    toolbar->addWidget(m_audioButton);

    m_stemsButton = new QToolButton;
    m_stemsButton->setText("Separate Stems");
    m_stemsButton->setToolTip("Split the song into drums, bass, vocals and other, to see and solo each (takes about half a minute)");
    m_stemsButton->setFocusPolicy(Qt::NoFocus);
    connect(m_stemsButton, &QToolButton::clicked, this, &SongAnnotatorWindow::separateStems);
    toolbar->addWidget(m_stemsButton);

    auto *spacer = new QWidget;
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    toolbar->addWidget(spacer);
    m_status = new QLabel;
    m_status->setContentsMargins(8, 0, 8, 0);
    toolbar->addWidget(m_status);

    m_undoAction = toolbar->addAction(style()->standardIcon(QStyle::SP_ArrowBack), "Undo", m_view, &SongAnnotationView::undo);
    m_redoAction = toolbar->addAction(style()->standardIcon(QStyle::SP_ArrowForward), "Redo", m_view, &SongAnnotationView::redo);
    m_undoAction->setShortcut(QKeySequence::Undo);
    m_redoAction->setShortcut(QKeySequence::Redo);
    QAction *saveAction = toolbar->addAction("Save", this, &SongAnnotatorWindow::save);
    saveAction->setShortcut(QKeySequence::Save);
    saveAction->setToolTip("Save the notation to the song (Ctrl+S)");
    addAction(m_undoAction);
    addAction(m_redoAction);
    addAction(saveAction);
    connect(m_view, &SongAnnotationView::historyChanged, this, [this](){
        m_undoAction->setEnabled(m_view->canUndo());
        m_redoAction->setEnabled(m_view->canRedo());
    });
    m_undoAction->setEnabled(false);
    m_redoAction->setEnabled(false);

    auto *hints = new QLabel("Space play/pause  ·  M add a moment, R start/end a span, at the playhead on the "
                             "highlighted track  ·  click/Shift-click/drag a box to select  ·  drag to move "
                             "(Alt: no snap)  ·  double-click a track to add  ·  P paint, Shift-drag erases  ·  "
                             "Cmd+D duplicate, Cmd+C/V copy/paste at the playhead  ·  ←/→ beat, Shift bar  ·  "
                             "M/S beside a stem mutes/solos it");
    hints->setContentsMargins(10, 4, 10, 6);
    hints->setStyleSheet("color: palette(mid);");
    hints->setWordWrap(true);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(toolbar);
    layout->addWidget(m_view, 1);
    layout->addWidget(hints);

    // Keys, wherever focus is in the window.
    addShortcut(Qt::Key_Space, [this](){ m_player->togglePlay(); });
    addShortcut(Qt::Key_M, [this](){ m_view->addMomentAtPlayhead(); });
    addShortcut(Qt::Key_R, [this](){ m_view->toggleSpanAtPlayhead(); });
    addShortcut(Qt::Key_Delete, [this](){ m_view->deleteSelection(); });
    addShortcut(Qt::Key_Backspace, [this](){ m_view->deleteSelection(); });
    addShortcut(Qt::Key_Escape, [this](){ m_view->cancel(); });
    addShortcut(QKeySequence::SelectAll, [this](){ m_view->selectAll(); });
    addShortcut(QKeySequence::Copy, [this](){ m_view->copySelection(); });
    addShortcut(QKeySequence::Cut, [this](){ m_view->cutSelection(); });
    addShortcut(QKeySequence::Paste, [this](){ m_view->paste(); });
    addShortcut(Qt::CTRL | Qt::Key_D, [this](){ m_view->duplicateSelection(); });
    addShortcut(Qt::Key_P, [this](){
        m_view->setTool(m_view->tool() == SongAnnotationView::Tool::Paint ? SongAnnotationView::Tool::Select
                                                                         : SongAnnotationView::Tool::Paint);
    });
    addShortcut(Qt::Key_V, [this](){ m_view->setTool(SongAnnotationView::Tool::Select); });
    addShortcut(Qt::Key_Home, [this](){ m_player->seek(0.0); m_view->update(); });
    addShortcut(Qt::Key_F, [this](){ m_view->zoomToFit(); });
    addShortcut(Qt::Key_Equal, [this](){ m_view->zoomIn(); });
    addShortcut(Qt::Key_Plus, [this](){ m_view->zoomIn(); });
    addShortcut(Qt::Key_Minus, [this](){ m_view->zoomOut(); });
    addShortcut(Qt::Key_Left, [this](){ m_view->stepPlayhead(-1); });
    addShortcut(Qt::Key_Right, [this](){ m_view->stepPlayhead(1); });
    addShortcut(Qt::SHIFT | Qt::Key_Left, [this](){ m_view->stepPlayhead(-std::max(1, m_data.beats().beatsPerBar())); });
    addShortcut(Qt::SHIFT | Qt::Key_Right, [this](){ m_view->stepPlayhead(std::max(1, m_data.beats().beatsPerBar())); });

    connect(m_view, &SongAnnotationView::edited, this, [this](){ setModified(true); });
    connect(m_player, &StemPlayer::positionChanged, this, &SongAnnotatorWindow::updateTime);
    connect(m_player, &StemPlayer::playingChanged, this, [this](bool t_playing){
        m_playAction->setIcon(style()->standardIcon(t_playing ? QStyle::SP_MediaPause : QStyle::SP_MediaPlay));
    });
    connect(m_player, &StemPlayer::loaded, this, [this](){
        m_status->clear();
        updateStemsButton();
        updateTime();
    });
    connect(m_player, &StemPlayer::loadFailed, this, [this](const QString &t_error){
        m_status->setText("Couldn't load the audio");
        QMessageBox::warning(this, "Annotate Song", t_error);
        updateStemsButton();
    });
    connect(m_runner, &SongAnalysisRunner::progress, m_status, &QLabel::setText);
    connect(m_runner, &SongAnalysisRunner::finished, this, [this](bool t_ok, const QString &, const QString &t_error){
        if(!t_ok)
        {
            m_status->clear();
            if(t_error != "Cancelled.")
                QMessageBox::warning(this, "Separate Stems", t_error);
            updateStemsButton();
            return;
        }
        const double at = m_player->position();
        loadAudio();
        connect(m_player, &StemPlayer::loaded, this, [this, at](){ m_player->seek(at); }, Qt::SingleShotConnection);
    });
}

SongAnnotatorWindow::~SongAnnotatorWindow()
{
    openWindows().remove(m_key);
}

QAction *SongAnnotatorWindow::addShortcut(const QKeySequence &t_key, const std::function<void()> &t_handler)
{
    auto *action = new QAction(this);
    action->setShortcut(t_key);
    action->setShortcutContext(Qt::WindowShortcut);
    connect(action, &QAction::triggered, this, t_handler);
    addAction(action);
    return action;
}

// ---- Song and audio --------------------------------------------------------

void SongAnnotatorWindow::setSong(const SongData &t_data, const QString &t_title)
{
    m_data = t_data;
    m_title = t_title;
    m_view->setSongData(&m_data);
    updateTitle();
    show();

    m_audioPath = m_data.sourcePath();
    if(m_audioPath.isEmpty() || !QFileInfo(m_audioPath).isFile())
        m_audioPath.clear();
    loadAudio();
}

void SongAnnotatorWindow::chooseAudio()
{
    SongData probe;
    const QString path = SongAnalysisDialog::audioFileFor(probe, this);
    if(path.isEmpty())
        return;
    m_audioPath = path;
    loadAudio();
}

void SongAnnotatorWindow::loadAudio()
{
    updateStemsButton();
    if(m_audioPath.isEmpty())
    {
        m_status->setText("No local audio for this song");
        return;
    }
    QVector<StemPlayer::Source> sources{{"mix", m_audioPath}};
    const QMap<QString, QString> stems = SongAnalysisRunner::stemFilesFor(m_audioPath);
    for(const QString &name : kStemOrder)
        if(stems.contains(name))
            sources.append({name, stems.value(name)});
    m_status->setText(sources.size() > 1 ? "Loading audio and stems..." : "Loading audio...");
    m_player->load(sources);
}

void SongAnnotatorWindow::separateStems()
{
    if(m_audioPath.isEmpty() || m_runner->isRunning())
        return;
    m_stemsButton->setEnabled(false);
    m_runner->separateStems(m_audioPath);
}

void SongAnnotatorWindow::updateStemsButton()
{
    const bool hasAudio = !m_audioPath.isEmpty();
    m_audioButton->setVisible(!hasAudio);
    const bool hasStems = hasAudio && !SongAnalysisRunner::stemFilesFor(m_audioPath).isEmpty();
    m_stemsButton->setVisible(hasAudio && !hasStems);
    m_stemsButton->setEnabled(!m_runner->isRunning());
}

void SongAnnotatorWindow::updateTime()
{
    const double t = m_player->position();
    const QString bar = m_view->barBeatAt(t);
    m_timeLabel->setText(formatTime(t) + (bar.isEmpty() ? QString() : "   bar " + bar));
}

// ---- Saving ----------------------------------------------------------------

void SongAnnotatorWindow::setModified(bool t_modified)
{
    if(m_modified == t_modified)
        return;
    m_modified = t_modified;
    updateTitle();
}

void SongAnnotatorWindow::updateTitle()
{
    setWindowTitle(QString("Annotate - %1%2").arg(m_title, m_modified ? " *" : ""));
}

bool SongAnnotatorWindow::save()
{
    SongLibrary *library = photonApp->songLibrary();
    if(m_songId >= 0)
    {
        SongLibraryEntry *song = library ? library->findSongById(m_songId) : nullptr;
        if(!song)
        {
            QMessageBox::warning(this, "Annotate Song", "The song is no longer in the library.");
            return false;
        }
        SongData stored = library->songDataFor(*song);
        stored.setSections(m_data.sections());
        stored.setEvents(m_data.events());
        library->saveSongData(*song, stored);

        // Open sequences of the song carry their own copy, which would
        // otherwise overwrite this on their next save.
        for(Sequence *sequence : photonApp->sequences()->sequences())
        {
            SongLibraryEntry *linked = library->findSongBySequencePath(sequence->filePath());
            if(!linked || linked->id != m_songId)
                continue;
            sequence->songData()->setSections(m_data.sections());
            sequence->songData()->setEvents(m_data.events());
            emit sequence->songDataChanged();
        }
    }
    else if(m_sequence)
    {
        m_sequence->songData()->setSections(m_data.sections());
        m_sequence->songData()->setEvents(m_data.events());
        emit m_sequence->songDataChanged();
    }
    else
    {
        QMessageBox::warning(this, "Annotate Song", "The sequence this song came from has been closed.");
        return false;
    }

    // The reference copy the analysis tool is tuned against.
    QString note = "Saved";
    const QString toolDir = ApplicationSettings::songAnalysisToolPath();
    if(!toolDir.isEmpty() && QFileInfo(toolDir).isDir() && !m_audioPath.isEmpty())
    {
        QDir(toolDir).mkpath("annotations");
        SongData reference = m_data;
        reference.sortNotation();
        reference.setSourcePath(m_audioPath);
        const QString path = QDir(toolDir).filePath("annotations/" + QFileInfo(m_audioPath).completeBaseName() + ".json");
        if(SongNotationExport::exportFile(path, reference))
            note += " (reference copy in annotations/)";
    }
    m_status->setText(note);
    setModified(false);
    return true;
}

void SongAnnotatorWindow::closeEvent(QCloseEvent *t_event)
{
    if(m_modified)
    {
        const auto answer = QMessageBox::question(this, "Annotate Song", "Save your changes to this song's notation?",
                                                  QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
        if(answer == QMessageBox::Cancel || (answer == QMessageBox::Save && !save()))
        {
            t_event->ignore();
            return;
        }
    }
    m_player->pause();
    m_runner->cancel();
    t_event->accept();
}

} // namespace photon
