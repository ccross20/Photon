#ifndef PHOTON_SONGANNOTATIONVIEW_H
#define PHOTON_SONGANNOTATIONVIEW_H

#include <QPointer>
#include <QSet>
#include <QWidget>
#include "audio/songdata.h"
#include "photon-global.h"

namespace photon {

class StemPlayer;

/**
 * The song annotator's canvas, laid out like an animation dopesheet. Top to
 * bottom: a ruler (time and bar numbers), a waveform lane per stem, the
 * sections, then a track per notation type - moments (instants: a drop, an
 * impact) as keyframe diamonds, spans (stretches: the vocals, a build) as
 * bars. Beats and bars are drawn through everything.
 *
 * Moments and spans are selected like keyframes: click, Shift-click to add,
 * drag on empty track space for a box, then move, delete, duplicate, copy or
 * paste them together. The paint tool adds them by clicking or dragging
 * along a track (Shift erases).
 *
 * Navigation follows the sequence editor: the wheel pans, Ctrl/Cmd+wheel (or
 * a pinch) zooms around the cursor, a middle-drag pans. Clicking the ruler or
 * a waveform moves the playhead.
 *
 * Edits the SongData it's given in place, emitting edited(); keeps its own
 * undo history.
 */
class PHOTONCORE_EXPORT SongAnnotationView : public QWidget
{
    Q_OBJECT
public:
    enum class Snap { Off, Beat, Bar };
    enum class Tool { Select, Paint };

    explicit SongAnnotationView(QWidget *parent = nullptr);

    void setSongData(SongData *data);
    void setPlayer(StemPlayer *player);

    // Lanes are named after the player's tracks ("mix", "drums", "bass",
    // "vocals", "other"); a hidden lane is also left out of the layout.
    QStringList laneNames() const;
    void setLaneVisible(const QString &lane, bool visible);
    bool isLaneVisible(const QString &lane) const;

    void setSnap(Snap snap) { m_snap = snap; }
    Snap snap() const { return m_snap; }

    void setTool(Tool tool);
    Tool tool() const { return m_tool; }

    // Every notation type that can have a track, moments then spans, plus
    // any others the song uses.
    QByteArrayList trackTypes() const;
    bool isSpanTrack(const QByteArray &type) const;
    bool isTrackVisible(const QByteArray &type) const { return m_visibleTypes.contains(type); }
    void setTrackVisible(const QByteArray &type, bool visible);
    // Shows the tracks with something on them (and the common ones), or all.
    void showUsedTracks();
    void showAllTracks();

    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    bool isRecordingSpan() const { return m_recordStart >= 0.0; }
    int selectionCount() const { return int(m_selection.size()); }
    static bool canPaste();

    // Bar.beat of a time ("12.3"), empty without a beat grid.
    QString barBeatAt(double time) const;

public slots:
    void zoomToFit();
    void zoomIn();
    void zoomOut();
    void undo();
    void redo();
    void deleteSelection();
    // Copies of the selection, just after it (rounded up to whole bars).
    void duplicateSelection();
    void copySelection();
    void cutSelection();
    // At the playhead, keeping each one's track and its place relative to the
    // others; timed by the beat, so a copy from another song lands in time.
    void paste();
    void selectAll();
    // Adds a moment to the moment track last worked on, at the playhead
    // (snapped), for tapping along while it plays.
    void addMomentAtPlayhead();
    // First call starts a span on the span track last worked on, at the
    // playhead; the second ends it there.
    void toggleSpanAtPlayhead();
    // Stops recording a span, else clears the selection, else leaves the
    // paint tool.
    void cancel();
    void stepPlayhead(int beats);

signals:
    void edited();
    void historyChanged();
    void selectionChanged();
    void toolChanged(SongAnnotationView::Tool tool);
    void tracksChanged();

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    bool event(QEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;
    void leaveEvent(QEvent *) override;

private:
    struct Lane
    {
        QString name;
        QString label;
        QColor color;
        QByteArrayList features;   // drawn from these when the stem isn't loaded
        bool visible = true;
        QRect rect;
    };
    struct Track
    {
        QByteArray type;
        bool span = false;
        QRect rect;                // where it's drawn, after scrolling
    };
    enum class Part { None, Gutter, Ruler, Lane, Sections, Track };
    enum class Drag { None, Pan, Scrub, Move, SpanStart, SpanEnd, SectionEdge, Marquee, Paint };
    struct Hit
    {
        Part part = Part::None;
        int lane = -1;
        int track = -1;       // index into m_tracks
        int index = -1;       // event or section index
        Drag drag = Drag::None;
        bool edgeIsEnd = false;
    };

    // Geometry
    void layoutLanes();
    void rebuildTracks();
    QRect contentRect() const;
    double timeToX(double time) const;
    double xToTime(double x) const;
    void setView(double start, double pixelsPerSecond);
    void scrollTracks(int pixels);
    double duration() const;
    void followPlayhead(double time);

    // Beats
    bool isDownbeat(int beat) const;
    int barNumber(int beat) const;
    double snapped(double time, Qt::KeyboardModifiers, bool toBars = false) const;
    bool snapsTo(Qt::KeyboardModifiers) const;
    // The snap grid's points between two times, and the cell around a time.
    QVector<double> gridPoints(double from, double to, Qt::KeyboardModifiers) const;
    QPair<double, double> gridCell(double time, Qt::KeyboardModifiers) const;
    // Fractional beat index of a time, and back, extrapolating past the ends.
    double beatPosition(double time) const;
    double timeAtBeat(double position) const;
    double barLength(double at) const;

    // Drawing
    void drawRuler(QPainter &);
    void drawGrid(QPainter &);
    void drawLane(QPainter &, const Lane &, int track);
    void drawGutter(QPainter &);
    void drawSections(QPainter &);
    void drawTracks(QPainter &);
    QRect muteRect(const Lane &) const;
    QRect soloRect(const Lane &) const;

    // Notation
    int trackIndex(const QByteArray &type) const;
    QVector<int> eventsOn(const QByteArray &type) const;
    QRectF itemRect(const SongEvent &, const Track &) const;
    Hit hitTest(const QPoint &) const;
    void pushUndo();
    void changed();
    void setSelection(const QSet<int> &events);
    void selectSection(int index);
    void setActiveTrack(const QByteArray &type);
    void seek(double time);
    double playhead() const;
    int addEvent(const QByteArray &type, double time, double duration);
    void addSectionAt(double time);
    void removeEvents(QList<int> indices);
    // Pastes items copied as (event, start, end) in beats (or seconds),
    // starting from a beat position; selects what it added.
    void pasteAt(double time);
    void pasteItems(const QVector<SongEvent> &events, const QVector<double> &starts,
                    const QVector<double> &ends, bool inBeats, double at);
    void applyPaint(double time, Qt::KeyboardModifiers);
    void eventMenu(QMenu &, int index);
    void sectionMenu(QMenu &, int index, double time);
    void trackMenu(QMenu &, int track, double time);

    SongData *m_data = nullptr;
    QPointer<StemPlayer> m_player;
    QVector<Lane> m_lanes;
    QVector<Track> m_tracks;
    QSet<QByteArray> m_visibleTypes;
    QRect m_rulerRect, m_sectionsRect, m_tracksRect;
    int m_trackScroll = 0;

    double m_start = 0.0;          // seconds at the content's left edge
    double m_pps = 20.0;           // pixels per second
    bool m_framed = false;
    double m_playhead = 0.0;       // when there's no audio to play
    Snap m_snap = Snap::Beat;
    Tool m_tool = Tool::Select;
    QByteArray m_momentTrack = "impact";
    QByteArray m_spanTrack = "build";

    QSet<int> m_selection;         // event indices
    int m_selectedSection = -1;
    Hit m_hover;

    Drag m_drag = Drag::None;
    int m_dragIndex = -1;
    int m_dragTrack = -1;
    QPoint m_pressPos;
    double m_pressTime = 0.0;
    bool m_dragPushed = false;
    bool m_dragEdgeIsEnd = false;
    bool m_pressSelected = false;  // pressed an already selected item (click alone narrows to it)
    QVector<QPair<int, SongEvent>> m_dragOrigin;   // the moved events as they were at the press
    QVector<SongEvent> m_strokeBase;               // events before this paint stroke
    QSet<int> m_marqueeBase;
    QRect m_marquee;
    double m_recordStart = -1.0;   // span being recorded at the playhead

    using Snapshot = QPair<QVector<SongSection>, QVector<SongEvent>>;
    QVector<Snapshot> m_undo, m_redo;
};

} // namespace photon

#endif // PHOTON_SONGANNOTATIONVIEW_H
