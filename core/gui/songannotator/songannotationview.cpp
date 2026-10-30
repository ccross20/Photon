#include <QContextMenuEvent>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <limits>
#include "songannotationview.h"
#include "notationstyle.h"
#include "audio/stemplayer.h"

namespace photon {

using namespace notationstyle;

namespace {

constexpr int kGutter = 130;
constexpr int kRuler = 34;
constexpr int kSectionsHeight = 26;
constexpr int kTrack = 20;
constexpr int kMinTracksShown = 4;
constexpr int kLaneGap = 1;
constexpr int kMinLane = 36;
constexpr int kMaxLane = 150;
constexpr int kEdgeGrab = 4;
constexpr int kMomentGrab = 6;
constexpr int kUndoLimit = 200;

const QColor kBackground(28, 28, 31);
const QColor kLaneBackground(35, 35, 39);
const QColor kTrackBackground(33, 33, 37);
const QColor kTrackBackgroundAlt(38, 38, 43);
const QColor kGutterBackground(42, 42, 47);
const QColor kActiveTrack(58, 62, 74);
const QColor kText(205, 205, 212);
const QColor kDimText(130, 130, 140);
const QColor kPlayhead(255, 80, 70);

// Tracks shown to begin with, besides any the song has notation on.
const QByteArrayList kCommonTracks = {"drop", "impact", "vocals", "drums", "bass", "build", "dropout"};

QString formatTime(double t_seconds, bool t_tenths)
{
    const double t = std::max(0.0, t_seconds);
    const int total = int(std::floor(t));
    QString text = QString("%1:%2").arg(total / 60).arg(total % 60, 2, 10, QChar('0'));
    if(t_tenths)
        text += QString(".%1").arg(int((t - total) * 10));
    return text;
}

// Copied moments and spans, shared by every annotator window so they paste
// into another song. Times are relative to the first one: in beats when the
// song they came from had a beat grid, else in seconds.
struct Clipboard
{
    QVector<SongEvent> events;
    QVector<double> starts, ends;
    bool inBeats = false;
};

Clipboard &clipboard()
{
    static Clipboard clip;
    return clip;
}

QPainterPath diamond(const QRectF &t_rect)
{
    QPainterPath path;
    const QPointF c = t_rect.center();
    path.moveTo(c.x(), t_rect.top());
    path.lineTo(t_rect.right(), c.y());
    path.lineTo(c.x(), t_rect.bottom());
    path.lineTo(t_rect.left(), c.y());
    path.closeSubpath();
    return path;
}

} // namespace

SongAnnotationView::SongAnnotationView(QWidget *t_parent) : QWidget(t_parent)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMinimumHeight(kRuler + kSectionsHeight + kTrack * kMinTracksShown + 2 * kMinLane + 20);

    m_lanes = {
        {"mix",    "Mix",    QColor(150, 160, 185), {"level"}},
        {"drums",  "Drums",  QColor(255, 150, 60),  {"drums", "kick"}},
        {"bass",   "Bass",   QColor(80, 130, 230),  {"bass"}},
        {"vocals", "Vocals", QColor(230, 100, 190), {"vocal"}},
        {"other",  "Other",  QColor(80, 190, 230),  {"other", "instru"}},
    };
}

void SongAnnotationView::setSongData(SongData *t_data)
{
    m_data = t_data;
    m_undo.clear();
    m_redo.clear();
    m_selection.clear();
    m_selectedSection = -1;
    m_framed = false;
    m_trackScroll = 0;
    showUsedTracks();
    emit historyChanged();
    emit selectionChanged();
    if(width() > kGutter)
        zoomToFit();
    update();
}

void SongAnnotationView::setPlayer(StemPlayer *t_player)
{
    if(m_player)
        disconnect(m_player, nullptr, this, nullptr);
    m_player = t_player;
    if(!m_player)
        return;
    connect(m_player, &StemPlayer::positionChanged, this, [this](double t_time){
        if(m_player->isPlaying())
            followPlayhead(t_time);
        update();
    });
    connect(m_player, &StemPlayer::loaded, this, [this](){
        if(!m_framed)
            zoomToFit();
        update();
    });
}

QStringList SongAnnotationView::laneNames() const
{
    QStringList names;
    for(const Lane &lane : m_lanes)
        names.append(lane.name);
    return names;
}

void SongAnnotationView::setLaneVisible(const QString &t_lane, bool t_visible)
{
    for(Lane &lane : m_lanes)
        if(lane.name == t_lane)
            lane.visible = t_visible;
    layoutLanes();
    update();
}

bool SongAnnotationView::isLaneVisible(const QString &t_lane) const
{
    for(const Lane &lane : m_lanes)
        if(lane.name == t_lane)
            return lane.visible;
    return false;
}

void SongAnnotationView::setTool(Tool t_tool)
{
    if(m_tool == t_tool)
        return;
    m_tool = t_tool;
    unsetCursor();
    emit toolChanged(m_tool);
    update();
}

// ---- Tracks ----------------------------------------------------------------

QByteArrayList SongAnnotationView::trackTypes() const
{
    QByteArrayList moments = momentTypes(), spans = spanTypes();
    if(m_data)
    {
        for(const SongEvent &event : m_data->events())
        {
            if(moments.contains(event.type) || spans.contains(event.type))
                continue;
            if(isSpanTrack(event.type))
                spans.append(event.type);
            else
                moments.append(event.type);
        }
    }
    return moments + spans;
}

bool SongAnnotationView::isSpanTrack(const QByteArray &t_type) const
{
    if(isSpanType(t_type))
        return true;
    if(momentTypes().contains(t_type) || !m_data)
        return false;
    for(const SongEvent &event : m_data->events())
        if(event.type == t_type && event.duration > 0.0)
            return true;
    return false;
}

void SongAnnotationView::setTrackVisible(const QByteArray &t_type, bool t_visible)
{
    if(t_visible == m_visibleTypes.contains(t_type))
        return;
    if(t_visible)
        m_visibleTypes.insert(t_type);
    else
        m_visibleTypes.remove(t_type);
    // What's hidden can't be edited, so it can't stay selected either.
    if(!t_visible && m_data)
    {
        QSet<int> kept;
        for(int index : std::as_const(m_selection))
            if(m_data->events()[index].type != t_type)
                kept.insert(index);
        if(kept.size() != m_selection.size())
            setSelection(kept);
    }
    rebuildTracks();
}

void SongAnnotationView::showUsedTracks()
{
    m_visibleTypes = QSet<QByteArray>(kCommonTracks.cbegin(), kCommonTracks.cend());
    if(m_data)
        for(const SongEvent &event : m_data->events())
            m_visibleTypes.insert(event.type);
    rebuildTracks();
}

void SongAnnotationView::showAllTracks()
{
    const QByteArrayList types = trackTypes();
    m_visibleTypes = QSet<QByteArray>(types.cbegin(), types.cend());
    rebuildTracks();
}

void SongAnnotationView::rebuildTracks()
{
    m_tracks.clear();
    for(const QByteArray &type : trackTypes())
        if(m_visibleTypes.contains(type))
            m_tracks.append({type, isSpanTrack(type), QRect()});
    layoutLanes();
    emit tracksChanged();
    update();
}

int SongAnnotationView::trackIndex(const QByteArray &t_type) const
{
    for(int k = 0; k < m_tracks.size(); ++k)
        if(m_tracks[k].type == t_type)
            return k;
    return -1;
}

QVector<int> SongAnnotationView::eventsOn(const QByteArray &t_type) const
{
    QVector<int> out;
    if(!m_data)
        return out;
    const QVector<SongEvent> &events = m_data->events();
    for(int i = 0; i < events.size(); ++i)
        if(events[i].type == t_type)
            out.append(i);
    return out;
}

void SongAnnotationView::setActiveTrack(const QByteArray &t_type)
{
    if(isSpanTrack(t_type))
        m_spanTrack = t_type;
    else
        m_momentTrack = t_type;
    update();
}

// ---- Geometry --------------------------------------------------------------

void SongAnnotationView::layoutLanes()
{
    const int tracks = std::max(kMinTracksShown, int(m_tracks.size()));
    const int notation = kSectionsHeight + kLaneGap + tracks * kTrack;
    int visible = 0;
    for(const Lane &lane : m_lanes)
        visible += lane.visible ? 1 : 0;
    const int available = height() - kRuler - notation;
    const int laneHeight = visible ? std::clamp(available / visible - kLaneGap, kMinLane, kMaxLane) : 0;

    int y = kRuler;
    for(Lane &lane : m_lanes)
    {
        if(!lane.visible)
        {
            lane.rect = QRect();
            continue;
        }
        lane.rect = QRect(0, y, width(), laneHeight);
        y += laneHeight + kLaneGap;
    }
    m_rulerRect = QRect(0, 0, width(), kRuler);
    m_sectionsRect = QRect(0, y, width(), kSectionsHeight);
    y += kSectionsHeight + kLaneGap;
    m_tracksRect = QRect(0, y, width(), std::max(0, height() - y));

    // Too many tracks to fit scroll, from the gutter.
    m_trackScroll = std::clamp(m_trackScroll, 0, std::max(0, int(m_tracks.size()) * kTrack - m_tracksRect.height()));
    for(int k = 0; k < m_tracks.size(); ++k)
        m_tracks[k].rect = QRect(0, m_tracksRect.top() + k * kTrack - m_trackScroll, width(), kTrack);
}

void SongAnnotationView::scrollTracks(int t_pixels)
{
    m_trackScroll += t_pixels;
    layoutLanes();
    update();
}

QRect SongAnnotationView::contentRect() const
{
    return QRect(kGutter, 0, std::max(1, width() - kGutter), height());
}

double SongAnnotationView::timeToX(double t_time) const
{
    return kGutter + (t_time - m_start) * m_pps;
}

double SongAnnotationView::xToTime(double t_x) const
{
    return m_start + (t_x - kGutter) / m_pps;
}

double SongAnnotationView::duration() const
{
    double d = m_player && m_player->isLoaded() ? m_player->duration() : 0.0;
    if(d <= 0.0 && m_data)
        d = m_data->duration();
    if(d <= 0.0 && m_data && !m_data->beats().isEmpty())
        d = m_data->beats().beats().last();
    return std::max(d, 1.0);
}

void SongAnnotationView::setView(double t_start, double t_pps)
{
    const double width = contentRect().width();
    const double total = duration();
    m_pps = std::clamp(t_pps, width / (total * 1.5), 4000.0);
    const double margin = width * 0.5 / m_pps;
    m_start = std::clamp(t_start, -margin, std::max(-margin, total - margin));
    update();
}

void SongAnnotationView::zoomToFit()
{
    const double width = contentRect().width();
    const double total = duration();
    m_framed = m_player && m_player->isLoaded();
    setView(-total * 0.01, width / (total * 1.02));
}

void SongAnnotationView::zoomIn()
{
    const double anchor = timeToX(playhead()) >= kGutter && timeToX(playhead()) <= width()
                          ? playhead() : xToTime(kGutter + contentRect().width() / 2.0);
    const double x = timeToX(anchor);
    const double pps = m_pps * 1.5;
    setView(anchor - (x - kGutter) / pps, pps);
}

void SongAnnotationView::zoomOut()
{
    const double anchor = xToTime(kGutter + contentRect().width() / 2.0);
    const double pps = m_pps / 1.5;
    setView(anchor - contentRect().width() / 2.0 / pps, pps);
}

void SongAnnotationView::followPlayhead(double t_time)
{
    const double x = timeToX(t_time);
    const QRect content = contentRect();
    if(x > content.right() - 30 || x < content.left())
        setView(t_time - content.width() * 0.1 / m_pps, m_pps);
}

double SongAnnotationView::playhead() const
{
    return m_player && m_player->isLoaded() ? m_player->position() : m_playhead;
}

void SongAnnotationView::seek(double t_time)
{
    m_playhead = std::clamp(t_time, 0.0, duration());
    if(m_player && m_player->isLoaded())
        m_player->seek(m_playhead);
    update();
}

void SongAnnotationView::stepPlayhead(int t_beats)
{
    if(!m_data || m_data->beats().isEmpty() || t_beats == 0)
        return;
    const QVector<double> &beats = m_data->beats().beats();
    const double now = playhead();
    int index;
    if(t_beats > 0)
        index = int(std::upper_bound(beats.cbegin(), beats.cend(), now + 1e-3) - beats.cbegin()) + t_beats - 1;
    else
        index = int(std::lower_bound(beats.cbegin(), beats.cend(), now - 1e-3) - beats.cbegin()) - 1 + t_beats + 1;
    index = std::clamp(index, 0, int(beats.size()) - 1);
    seek(beats[index]);
    followPlayhead(beats[index]);
}

// ---- Beats -----------------------------------------------------------------

bool SongAnnotationView::isDownbeat(int t_beat) const
{
    const BeatGrid &grid = m_data->beats();
    const int perBar = std::max(1, grid.beatsPerBar());
    return (t_beat + grid.barStartOffset()) % perBar == 0;
}

int SongAnnotationView::barNumber(int t_beat) const
{
    const BeatGrid &grid = m_data->beats();
    const int perBar = std::max(1, grid.beatsPerBar());
    // Beats before the first downbeat are a pickup: bar 0.
    return (t_beat + grid.barStartOffset()) / perBar + (grid.barStartOffset() == 0 ? 1 : 0);
}

QString SongAnnotationView::barBeatAt(double t_time) const
{
    if(!m_data || m_data->beats().isEmpty())
        return {};
    const BeatGrid &grid = m_data->beats();
    const int beat = grid.beatIndexBefore(t_time + 1e-3);
    if(beat < 0)
        return {};
    const int perBar = std::max(1, grid.beatsPerBar());
    return QString("%1.%2").arg(barNumber(beat)).arg((beat + grid.barStartOffset()) % perBar + 1);
}

bool SongAnnotationView::snapsTo(Qt::KeyboardModifiers t_modifiers) const
{
    const bool free = (m_snap == Snap::Off) != bool(t_modifiers & Qt::AltModifier);
    return !free && m_data && !m_data->beats().isEmpty();
}

double SongAnnotationView::snapped(double t_time, Qt::KeyboardModifiers t_modifiers, bool t_toBars) const
{
    if(!snapsTo(t_modifiers))
        return std::max(0.0, t_time);
    const bool bars = t_toBars || m_snap == Snap::Bar;
    const QVector<double> &beats = m_data->beats().beats();
    double best = t_time, bestDistance = std::numeric_limits<double>::max();
    const int near = int(std::lower_bound(beats.cbegin(), beats.cend(), t_time) - beats.cbegin());
    const int reach = bars ? 2 * std::max(1, m_data->beats().beatsPerBar()) : 2;
    for(int i = std::max(0, near - reach); i < std::min(int(beats.size()), near + reach); ++i)
    {
        if(bars && !isDownbeat(i))
            continue;
        const double distance = std::abs(beats[i] - t_time);
        if(distance < bestDistance)
        {
            bestDistance = distance;
            best = beats[i];
        }
    }
    return best;
}

QVector<double> SongAnnotationView::gridPoints(double t_from, double t_to, Qt::KeyboardModifiers t_modifiers) const
{
    QVector<double> out;
    if(!snapsTo(t_modifiers))
        return out;
    const bool bars = m_snap == Snap::Bar;
    const QVector<double> &beats = m_data->beats().beats();
    for(int i = int(std::lower_bound(beats.cbegin(), beats.cend(), t_from - 1e-6) - beats.cbegin());
        i < beats.size() && beats[i] <= t_to + 1e-6; ++i)
        if(!bars || isDownbeat(i))
            out.append(beats[i]);
    return out;
}

QPair<double, double> SongAnnotationView::gridCell(double t_time, Qt::KeyboardModifiers t_modifiers) const
{
    if(!snapsTo(t_modifiers))
        return {t_time, t_time};
    const bool bars = m_snap == Snap::Bar;
    const QVector<double> &beats = m_data->beats().beats();
    int i = m_data->beats().beatIndexBefore(t_time + 1e-6);
    while(bars && i >= 0 && !isDownbeat(i))
        --i;
    if(i < 0)
        return {std::max(0.0, t_time), beats.first()};
    int j = i + 1;
    while(bars && j < beats.size() && !isDownbeat(j))
        ++j;
    return {beats[i], j < beats.size() ? beats[j] : duration()};
}

double SongAnnotationView::beatPosition(double t_time) const
{
    const QVector<double> &beats = m_data->beats().beats();
    if(beats.size() < 2)
        return t_time;
    if(t_time < beats.first())
        return (t_time - beats[0]) / (beats[1] - beats[0]);
    if(t_time >= beats.last())
        return beats.size() - 1 + (t_time - beats.last()) / (beats.last() - beats[beats.size() - 2]);
    const int i = int(std::upper_bound(beats.cbegin(), beats.cend(), t_time) - beats.cbegin()) - 1;
    return i + (t_time - beats[i]) / (beats[i + 1] - beats[i]);
}

double SongAnnotationView::timeAtBeat(double t_position) const
{
    const QVector<double> &beats = m_data->beats().beats();
    if(beats.size() < 2)
        return t_position;
    const int last = int(beats.size()) - 1;
    if(t_position < 0.0)
        return beats[0] + t_position * (beats[1] - beats[0]);
    if(t_position >= last)
        return beats[last] + (t_position - last) * (beats[last] - beats[last - 1]);
    const int i = int(std::floor(t_position));
    return beats[i] + (t_position - i) * (beats[i + 1] - beats[i]);
}

double SongAnnotationView::barLength(double t_at) const
{
    const BeatGrid &grid = m_data->beats();
    if(grid.count() < 2)
        return 2.0;
    const double p = beatPosition(t_at);
    return timeAtBeat(p + std::max(1, grid.beatsPerBar())) - t_at;
}

// ---- Editing ---------------------------------------------------------------

void SongAnnotationView::pushUndo()
{
    if(!m_data)
        return;
    m_undo.append({m_data->sections(), m_data->events()});
    if(m_undo.size() > kUndoLimit)
        m_undo.removeFirst();
    m_redo.clear();
    emit historyChanged();
}

void SongAnnotationView::undo()
{
    if(!m_data || m_undo.isEmpty())
        return;
    m_redo.append({m_data->sections(), m_data->events()});
    const Snapshot snapshot = m_undo.takeLast();
    m_data->sections() = snapshot.first;
    m_data->events() = snapshot.second;
    setSelection({});
    emit historyChanged();
    changed();
}

void SongAnnotationView::redo()
{
    if(!m_data || m_redo.isEmpty())
        return;
    m_undo.append({m_data->sections(), m_data->events()});
    const Snapshot snapshot = m_redo.takeLast();
    m_data->sections() = snapshot.first;
    m_data->events() = snapshot.second;
    setSelection({});
    emit historyChanged();
    changed();
}

void SongAnnotationView::changed()
{
    update();
    emit edited();
}

void SongAnnotationView::setSelection(const QSet<int> &t_events)
{
    m_selection = t_events;
    if(!m_selection.isEmpty())
        m_selectedSection = -1;
    emit selectionChanged();
    update();
}

void SongAnnotationView::selectSection(int t_index)
{
    m_selectedSection = t_index;
    if(t_index >= 0)
        m_selection.clear();
    emit selectionChanged();
    update();
}

int SongAnnotationView::addEvent(const QByteArray &t_type, double t_time, double t_duration)
{
    SongEvent event;
    event.time = t_time;
    event.duration = t_duration;
    event.type = t_type;
    m_data->events().append(event);
    if(!m_visibleTypes.contains(t_type))
        setTrackVisible(t_type, true);
    return int(m_data->events().size()) - 1;
}

void SongAnnotationView::removeEvents(QList<int> t_indices)
{
    std::sort(t_indices.begin(), t_indices.end(), std::greater<int>());
    t_indices.erase(std::unique(t_indices.begin(), t_indices.end()), t_indices.end());
    for(int index : std::as_const(t_indices))
        m_data->events().removeAt(index);
    setSelection({});
}

void SongAnnotationView::addMomentAtPlayhead()
{
    if(!m_data)
        return;
    const double time = snapped(playhead(), Qt::NoModifier);
    for(const SongEvent &event : m_data->events())
        if(event.type == m_momentTrack && std::abs(event.time - time) < 0.05)
            return;
    pushUndo();
    setSelection({addEvent(m_momentTrack, time, 0.0)});
    changed();
}

void SongAnnotationView::toggleSpanAtPlayhead()
{
    if(!m_data)
        return;
    const double time = snapped(playhead(), Qt::NoModifier);
    if(m_recordStart < 0.0)
    {
        m_recordStart = time;
        if(!m_visibleTypes.contains(m_spanTrack))
            setTrackVisible(m_spanTrack, true);
        update();
        return;
    }
    const double start = std::min(m_recordStart, time), end = std::max(m_recordStart, time);
    m_recordStart = -1.0;
    if(end - start < 0.05)
    {
        update();
        return;
    }
    pushUndo();
    setSelection({addEvent(m_spanTrack, start, end - start)});
    changed();
}

void SongAnnotationView::cancel()
{
    if(m_recordStart >= 0.0)
        m_recordStart = -1.0;
    else if(!m_selection.isEmpty() || m_selectedSection >= 0)
    {
        m_selection.clear();
        selectSection(-1);
    }
    else if(m_tool == Tool::Paint)
        setTool(Tool::Select);
    update();
}

void SongAnnotationView::deleteSelection()
{
    if(!m_data)
        return;
    if(m_selectedSection >= 0)
    {
        pushUndo();
        QVector<SongSection> &sections = m_data->sections();
        // The one before takes over its time, keeping the song tiled.
        if(m_selectedSection > 0 && std::abs(sections[m_selectedSection - 1].end - sections[m_selectedSection].start) < 1e-3)
            sections[m_selectedSection - 1].end = sections[m_selectedSection].end;
        sections.removeAt(m_selectedSection);
        selectSection(-1);
        changed();
        return;
    }
    if(m_selection.isEmpty())
        return;
    pushUndo();
    removeEvents(m_selection.values());
    changed();
}

void SongAnnotationView::selectAll()
{
    if(!m_data)
        return;
    QSet<int> all;
    for(int i = 0; i < m_data->events().size(); ++i)
        if(m_visibleTypes.contains(m_data->events()[i].type))
            all.insert(i);
    setSelection(all);
}

void SongAnnotationView::copySelection()
{
    if(!m_data || m_selection.isEmpty())
        return;
    QList<int> indices = m_selection.values();
    std::sort(indices.begin(), indices.end(), [this](int a, int b){ return m_data->events()[a].time < m_data->events()[b].time; });
    Clipboard clip;
    clip.inBeats = m_data->beats().count() >= 2;
    // Relative to the grid point nearest the first one, so pasting at a beat
    // keeps anything off the beat off it by as much.
    const double first = snapped(m_data->events()[indices.first()].time, Qt::NoModifier);
    const double origin = clip.inBeats ? beatPosition(first) : first;
    for(int index : std::as_const(indices))
    {
        const SongEvent &event = m_data->events()[index];
        const double end = event.time + event.duration;
        clip.events.append(event);
        clip.starts.append((clip.inBeats ? beatPosition(event.time) : event.time) - origin);
        clip.ends.append((clip.inBeats ? beatPosition(end) : end) - origin);
    }
    clipboard() = clip;
}

void SongAnnotationView::cutSelection()
{
    copySelection();
    deleteSelection();
}

bool SongAnnotationView::canPaste()
{
    return !clipboard().events.isEmpty();
}

void SongAnnotationView::paste()
{
    if(!m_data || !canPaste())
        return;
    pasteAt(snapped(playhead(), Qt::NoModifier));
}

void SongAnnotationView::pasteAt(double t_time)
{
    const Clipboard &clip = clipboard();
    const bool beats = m_data->beats().count() >= 2;
    if(clip.inBeats == beats || !clip.inBeats)
    {
        // Seconds into a song with a grid paste as seconds.
        pasteItems(clip.events, clip.starts, clip.ends, clip.inBeats, clip.inBeats ? beatPosition(t_time) : t_time);
        return;
    }
    // Beats into a song with no grid: half a second each.
    QVector<double> starts = clip.starts, ends = clip.ends;
    for(double &s : starts)
        s *= 0.5;
    for(double &e : ends)
        e *= 0.5;
    pasteItems(clip.events, starts, ends, false, t_time);
}

void SongAnnotationView::duplicateSelection()
{
    if(!m_data || m_selection.isEmpty())
        return;
    QVector<SongEvent> events;
    QVector<double> starts, ends;
    double first = std::numeric_limits<double>::max(), last = 0.0;
    for(int index : std::as_const(m_selection))
    {
        const SongEvent &event = m_data->events()[index];
        first = std::min(first, event.time);
        last = std::max(last, event.time + event.duration);
    }
    // Just after the selection, whole bars on so it stays in the bar.
    const bool beats = m_data->beats().count() >= 2;
    const double origin = beats ? beatPosition(first) : first;
    double offset = std::max(last - first, 0.05);
    if(beats)
    {
        const int perBar = std::max(1, m_data->beats().beatsPerBar());
        offset = std::max(1.0, std::ceil((beatPosition(last) - origin - 1e-3) / perBar)) * perBar;
    }
    for(int index : std::as_const(m_selection))
    {
        const SongEvent &event = m_data->events()[index];
        events.append(event);
        starts.append((beats ? beatPosition(event.time) : event.time) - origin);
        ends.append((beats ? beatPosition(event.time + event.duration) : event.time + event.duration) - origin);
    }
    pasteItems(events, starts, ends, beats, origin + offset);
}

void SongAnnotationView::pasteItems(const QVector<SongEvent> &t_events, const QVector<double> &t_starts,
                                    const QVector<double> &t_ends, bool t_inBeats, double t_at)
{
    pushUndo();
    QSet<int> added;
    for(int k = 0; k < t_events.size(); ++k)
    {
        SongEvent event = t_events[k];
        const double start = t_inBeats ? timeAtBeat(t_at + t_starts[k]) : t_at + t_starts[k];
        const double end = t_inBeats ? timeAtBeat(t_at + t_ends[k]) : t_at + t_ends[k];
        if(start < 0.0 || start > duration())
            continue;
        event.time = start;
        event.duration = event.duration > 0.0 ? std::max(0.05, end - start) : 0.0;
        event.source.clear();
        event.confidence = 1.0f;
        m_data->events().append(event);
        added.insert(int(m_data->events().size()) - 1);
        if(!m_visibleTypes.contains(event.type))
            setTrackVisible(event.type, true);
    }
    setSelection(added);
    changed();
}

void SongAnnotationView::applyPaint(double t_time, Qt::KeyboardModifiers t_modifiers)
{
    if(m_dragTrack < 0 || m_dragTrack >= m_tracks.size())
        return;
    const Track &track = m_tracks[m_dragTrack];
    const bool erase = t_modifiers & Qt::ShiftModifier;
    const double a = std::max(0.0, std::min(m_pressTime, t_time)), b = std::max(m_pressTime, t_time);
    QVector<SongEvent> events = m_strokeBase;

    if(track.span)
    {
        // The grid cells the stroke covers, end to end.
        const double from = gridCell(a, t_modifiers).first, to = gridCell(b, t_modifiers).second;
        if(to - from > 1e-3)
        {
            QVector<SongEvent> out;
            SongEvent merged;
            merged.type = track.type;
            double start = from, end = to;
            bool templated = false;
            for(const SongEvent &event : std::as_const(events))
            {
                const double s = event.time, e = event.time + event.duration;
                if(event.type != track.type || e < from - 1e-3 || s > to + 1e-3)
                {
                    out.append(event);
                    continue;
                }
                if(erase)
                {
                    // Cut the stroke out of it, leaving what's either side.
                    if(from - s > 0.02)
                    {
                        SongEvent left = event;
                        left.duration = from - s;
                        out.append(left);
                    }
                    if(e - to > 0.02)
                    {
                        SongEvent right = event;
                        right.time = to;
                        right.duration = e - to;
                        out.append(right);
                    }
                }
                else
                {
                    // Joins what it touches into one span.
                    if(!templated)
                    {
                        merged = event;
                        templated = true;
                    }
                    start = std::min(start, s);
                    end = std::max(end, e);
                }
            }
            if(!erase)
            {
                merged.time = start;
                merged.duration = end - start;
                out.append(merged);
            }
            events = out;
        }
    }
    else
    {
        const double reach = std::max(0.03, kMomentGrab / m_pps);
        if(erase)
        {
            events.erase(std::remove_if(events.begin(), events.end(), [&](const SongEvent &e){
                return e.type == track.type && e.time >= a - reach && e.time <= b + reach;
            }), events.end());
        }
        else
        {
            // A moment on each grid point the stroke passes over; unsnapped,
            // just where it was pressed.
            QVector<double> points = gridPoints(snapped(a, t_modifiers), snapped(b, t_modifiers), t_modifiers);
            if(points.isEmpty() && !snapsTo(t_modifiers))
                points = {m_pressTime};
            for(double p : std::as_const(points))
            {
                const bool taken = std::any_of(events.cbegin(), events.cend(), [&](const SongEvent &e){
                    return e.type == track.type && std::abs(e.time - p) < reach;
                });
                if(taken)
                    continue;
                SongEvent event;
                event.type = track.type;
                event.time = p;
                events.append(event);
            }
        }
    }

    const QVector<SongEvent> &current = m_data->events();
    bool same = events.size() == current.size();
    for(int i = 0; same && i < events.size(); ++i)
        same = events[i].type == current[i].type && events[i].time == current[i].time && events[i].duration == current[i].duration;
    if(same)
        return;
    if(!m_dragPushed)
    {
        pushUndo();
        m_dragPushed = true;
    }
    m_data->events() = events;
    changed();
}

void SongAnnotationView::addSectionAt(double t_time)
{
    // Fills the gap it's in, from the bar, up to the next section or 8 bars.
    double gapStart = 0.0, gapEnd = duration();
    for(const SongSection &section : m_data->sections())
    {
        if(section.end <= t_time)
            gapStart = std::max(gapStart, section.end);
        if(section.start >= t_time)
            gapEnd = std::min(gapEnd, section.start);
    }
    const double start = std::max(gapStart, snapped(t_time, Qt::NoModifier, true) > t_time + 0.01
                                            ? gapStart : snapped(t_time, Qt::NoModifier, true));
    double length = 16.0;
    const BeatGrid &grid = m_data->beats();
    if(!grid.isEmpty())
    {
        const int beat = std::max(0, grid.beatIndexBefore(start + 1e-3));
        const int target = beat + 8 * std::max(1, grid.beatsPerBar());
        if(target < grid.count())
            length = grid.beats()[target] - start;
    }
    const double end = std::min(gapEnd, start + length);
    if(end - start < 0.1)
        return;

    pushUndo();
    SongSection section;
    section.start = start;
    section.end = end;
    section.type = "verse";
    m_data->sections().append(section);
    m_data->sortNotation();
    for(int i = 0; i < m_data->sections().size(); ++i)
        if(m_data->sections()[i].start == start)
            selectSection(i);
    changed();
}

// ---- Hit testing -----------------------------------------------------------

QRectF SongAnnotationView::itemRect(const SongEvent &t_event, const Track &t_track) const
{
    const double x0 = timeToX(t_event.time);
    if(!t_track.span)
        return QRectF(x0 - 5, t_track.rect.top() + (kTrack - 11) / 2.0, 11, 11);
    const double x1 = std::max(x0 + 3, timeToX(t_event.time + t_event.duration));
    return QRectF(x0, t_track.rect.top() + 3, x1 - x0, kTrack - 6);
}

SongAnnotationView::Hit SongAnnotationView::hitTest(const QPoint &t_pos) const
{
    Hit hit;
    if(!m_data)
        return hit;
    const int x = t_pos.x();

    int track = -1;
    if(m_tracksRect.contains(t_pos))
        for(int k = 0; k < m_tracks.size(); ++k)
            if(m_tracks[k].rect.contains(t_pos))
                track = k;

    if(x < kGutter)
    {
        hit.part = Part::Gutter;
        hit.track = track;
        for(int i = 0; i < m_lanes.size(); ++i)
            if(m_lanes[i].rect.contains(t_pos))
                hit.lane = i;
        return hit;
    }
    if(m_rulerRect.contains(t_pos))
    {
        hit.part = Part::Ruler;
        hit.drag = Drag::Scrub;
        return hit;
    }
    for(int i = 0; i < m_lanes.size(); ++i)
    {
        if(m_lanes[i].rect.contains(t_pos))
        {
            hit.part = Part::Lane;
            hit.lane = i;
            hit.drag = Drag::Scrub;
            return hit;
        }
    }
    if(m_sectionsRect.contains(t_pos))
    {
        hit.part = Part::Sections;
        const QVector<SongSection> &sections = m_data->sections();
        for(int i = 0; i < sections.size(); ++i)
        {
            const double x0 = timeToX(sections[i].start), x1 = timeToX(sections[i].end);
            if(std::abs(x - x1) <= kEdgeGrab || std::abs(x - x0) <= kEdgeGrab)
            {
                hit.index = i;
                hit.drag = Drag::SectionEdge;
                hit.edgeIsEnd = std::abs(x - x1) <= kEdgeGrab;
                return hit;
            }
        }
        for(int i = 0; i < sections.size(); ++i)
            if(x >= timeToX(sections[i].start) && x < timeToX(sections[i].end))
                hit.index = i;
        return hit;
    }
    if(track < 0)
        return hit;

    hit.part = Part::Track;
    hit.track = track;
    hit.drag = m_tool == Tool::Paint ? Drag::Paint : Drag::Marquee;
    const Track &t = m_tracks[track];
    double best = std::numeric_limits<double>::max();
    for(int index : eventsOn(t.type))
    {
        const SongEvent &event = m_data->events()[index];
        if(t.span)
        {
            const double x0 = timeToX(event.time), x1 = std::max(x0 + 3, timeToX(event.time + event.duration));
            if(x < x0 - kEdgeGrab || x > x1 + kEdgeGrab)
                continue;
            // The shortest span under the pointer wins (one inside another).
            const double length = x1 - x0;
            if(length >= best)
                continue;
            best = length;
            hit.index = index;
            hit.edgeIsEnd = std::abs(x - x1) <= kEdgeGrab;
            hit.drag = hit.edgeIsEnd ? Drag::SpanEnd : std::abs(x - x0) <= kEdgeGrab ? Drag::SpanStart : Drag::Move;
        }
        else
        {
            const double distance = std::abs(x - timeToX(event.time));
            if(distance > kMomentGrab || distance >= best)
                continue;
            best = distance;
            hit.index = index;
            hit.drag = Drag::Move;
        }
    }
    if(m_tool == Tool::Paint)
        hit.drag = Drag::Paint;
    return hit;
}

QRect SongAnnotationView::muteRect(const Lane &t_lane) const
{
    return QRect(kGutter - 50, t_lane.rect.center().y() - 9, 20, 18);
}

QRect SongAnnotationView::soloRect(const Lane &t_lane) const
{
    return QRect(kGutter - 26, t_lane.rect.center().y() - 9, 20, 18);
}

// ---- Painting --------------------------------------------------------------

void SongAnnotationView::resizeEvent(QResizeEvent *t_event)
{
    QWidget::resizeEvent(t_event);
    layoutLanes();
    if(!m_framed && m_data)
        zoomToFit();
}

void SongAnnotationView::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(rect(), kBackground);
    if(!m_data)
        return;
    QFont small = font();
    small.setPointSizeF(std::max(8.0, small.pointSizeF() - 2));
    painter.setFont(small);

    painter.save();
    painter.setClipRect(contentRect());
    for(int i = 0; i < m_lanes.size(); ++i)
        if(m_lanes[i].visible)
            drawLane(painter, m_lanes[i], m_player ? m_player->trackIndex(m_lanes[i].name) : -1);

    // Moments as lines through the waveforms (to check them against), and
    // the selected spans as a wash over them.
    const int waveBottom = m_sectionsRect.top();
    const QVector<SongEvent> &events = m_data->events();
    for(int i = 0; i < events.size(); ++i)
    {
        const SongEvent &event = events[i];
        const int k = trackIndex(event.type);
        if(k < 0)
            continue;
        const bool selected = m_selection.contains(i);
        QColor color = momentColor(event.type);
        if(m_tracks[k].span)
        {
            if(!selected)
                continue;
            color.setAlpha(34);
            const double x0 = timeToX(event.time), x1 = timeToX(event.time + event.duration);
            painter.fillRect(QRectF(x0, kRuler, x1 - x0, waveBottom - kRuler), color);
            continue;
        }
        const double x = timeToX(event.time);
        if(x < kGutter - 2 || x > width() + 2)
            continue;
        color.setAlpha(selected ? 220 : 70);
        painter.setPen(QPen(color, selected ? 1.5 : 1));
        painter.drawLine(QPointF(x, kRuler), QPointF(x, waveBottom));
    }

    painter.fillRect(QRect(kGutter, m_sectionsRect.top(), width(), m_sectionsRect.height()), kLaneBackground);
    drawSections(painter);
    painter.save();
    painter.setClipRect(contentRect().intersected(m_tracksRect));
    drawTracks(painter);
    painter.restore();
    drawGrid(painter);

    if(!m_marquee.isNull())
    {
        painter.setPen(QPen(QColor(150, 190, 255, 200), 1));
        painter.setBrush(QColor(120, 160, 255, 40));
        painter.drawRect(m_marquee);
        painter.setBrush(Qt::NoBrush);
    }

    // Playhead
    const double x = timeToX(playhead());
    painter.setPen(QPen(kPlayhead, 1.5));
    painter.drawLine(QPointF(x, 0), QPointF(x, height()));
    painter.restore();

    drawRuler(painter);
    drawGutter(painter);
}

void SongAnnotationView::drawRuler(QPainter &t_painter)
{
    const QRect ruler(kGutter, 0, width() - kGutter, kRuler);
    t_painter.fillRect(ruler, kGutterBackground);
    t_painter.save();
    t_painter.setClipRect(ruler);

    // Time along the top.
    static const double kSteps[] = {0.1, 0.25, 0.5, 1, 2, 5, 10, 15, 30, 60, 120, 300};
    double step = kSteps[std::size(kSteps) - 1];
    for(double s : kSteps)
        if(s * m_pps >= 64)
        {
            step = s;
            break;
        }
    const double t0 = std::floor(xToTime(kGutter) / step) * step;
    t_painter.setPen(kDimText);
    for(double t = std::max(0.0, t0); t < xToTime(width()); t += step)
    {
        const double x = timeToX(t);
        t_painter.drawLine(QPointF(x, 0), QPointF(x, 5));
        t_painter.drawText(QPointF(x + 3, 12), formatTime(t, step < 1.0));
    }

    // Bar numbers along the bottom.
    const BeatGrid &grid = m_data->beats();
    if(!grid.isEmpty())
    {
        const QVector<double> &beats = grid.beats();
        const int perBar = std::max(1, grid.beatsPerBar());
        const double barPx = (beats.last() - beats.first()) / std::max(1, int(beats.size()) - 1) * perBar * m_pps;
        int labelEvery = 1;
        while(barPx * labelEvery < 34 && labelEvery < 256)
            labelEvery *= 2;
        const int first = std::max(0, int(std::lower_bound(beats.cbegin(), beats.cend(), xToTime(kGutter) - 1.0) - beats.cbegin()));
        for(int i = first; i < beats.size(); ++i)
        {
            const double x = timeToX(beats[i]);
            if(x > width())
                break;
            if(!isDownbeat(i))
                continue;
            const int bar = barNumber(i);
            if((bar - 1) % labelEvery != 0)
                continue;
            t_painter.setPen(kText);
            t_painter.drawLine(QPointF(x, kRuler - 12), QPointF(x, kRuler));
            t_painter.drawText(QPointF(x + 3, kRuler - 3), QString::number(bar));
        }
    }

    // The playhead's handle.
    const double x = timeToX(playhead());
    QPainterPath handle;
    handle.moveTo(x - 5, 0);
    handle.lineTo(x + 5, 0);
    handle.lineTo(x, 8);
    handle.closeSubpath();
    t_painter.fillPath(handle, kPlayhead);
    t_painter.restore();
}

void SongAnnotationView::drawGrid(QPainter &t_painter)
{
    const BeatGrid &grid = m_data->beats();
    if(grid.isEmpty())
        return;
    const QVector<double> &beats = grid.beats();
    const int perBar = std::max(1, grid.beatsPerBar());
    const double beatPx = (beats.last() - beats.first()) / std::max(1, int(beats.size()) - 1) * m_pps;
    const bool drawBeats = beatPx >= 7.0;
    int barEvery = 1;
    while(beatPx * perBar * barEvery < 6.0 && barEvery < 256)
        barEvery *= 2;

    const int top = kRuler, bottom = height();
    const int first = std::max(0, int(std::lower_bound(beats.cbegin(), beats.cend(), xToTime(kGutter)) - beats.cbegin()) - 1);
    for(int i = first; i < beats.size(); ++i)
    {
        const double x = timeToX(beats[i]);
        if(x > width())
            break;
        QColor color;
        if(isDownbeat(i))
        {
            const int bar = barNumber(i) - 1;
            if(bar % barEvery != 0)
                continue;
            color = bar % 8 == 0 ? QColor(255, 255, 255, 70) : bar % 4 == 0 ? QColor(255, 255, 255, 45) : QColor(255, 255, 255, 26);
        }
        else if(drawBeats)
            color = QColor(255, 255, 255, 11);
        else
            continue;
        t_painter.setPen(QPen(color, 1));
        t_painter.drawLine(QPointF(x, top), QPointF(x, bottom));
    }
}

void SongAnnotationView::drawLane(QPainter &t_painter, const Lane &t_lane, int t_track)
{
    t_painter.fillRect(t_lane.rect, kLaneBackground);
    const int mid = t_lane.rect.center().y();
    const double half = t_lane.rect.height() * 0.46;

    const bool fromAudio = t_track >= 0 && m_player && m_player->isLoaded();
    const FeatureTrack *feature = nullptr;
    float featureMax = 1.0f;
    if(!fromAudio)
    {
        for(const QByteArray &id : t_lane.features)
            if((feature = m_data->feature(id)) && !feature->isEmpty())
                break;
        if(!feature || feature->isEmpty())
        {
            t_painter.setPen(kDimText);
            t_painter.drawText(t_lane.rect.adjusted(kGutter + 8, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft,
                               t_lane.name == "mix" ? "Loading audio..." : "No stem - Separate Stems to hear and see it");
            return;
        }
        float low = 0.0f;
        feature->range(low, featureMax);
        featureMax = std::max(featureMax, 1e-3f);
    }

    QColor color = t_lane.color;
    // A stem that's muted (or not soloed) is drawn faint.
    if(fromAudio && t_track > 0 && !m_player->isAudible(t_track) && !m_player->isAudible(0))
        color.setAlpha(60);
    else if(!fromAudio)
        color.setAlpha(150);   // a level envelope, not the waveform
    t_painter.setPen(QPen(color, 1));

    const int x0 = kGutter, x1 = width();
    for(int x = x0; x < x1; ++x)
    {
        const double ta = xToTime(x), tb = xToTime(x + 1);
        float low, high;
        if(fromAudio)
        {
            if(!m_player->peaks(t_track, ta, tb, low, high))
                continue;
        }
        else
        {
            float fLow, fHigh;
            if(!feature->rangeBetween(ta, tb, fLow, fHigh))
                continue;
            high = std::clamp(fHigh / featureMax, 0.0f, 1.0f);
            low = -high;
        }
        t_painter.drawLine(QPointF(x + 0.5, mid - high * half), QPointF(x + 0.5, mid - low * half + 0.5));
    }
}

void SongAnnotationView::drawGutter(QPainter &t_painter)
{
    t_painter.fillRect(QRect(0, 0, kGutter, height()), kGutterBackground);
    t_painter.setPen(QColor(0, 0, 0, 120));
    t_painter.drawLine(kGutter - 1, 0, kGutter - 1, height());

    const bool stems = m_player && m_player->isLoaded() && m_player->trackCount() > 1;
    for(const Lane &lane : m_lanes)
    {
        if(!lane.visible)
            continue;
        const int track = m_player ? m_player->trackIndex(lane.name) : -1;
        t_painter.fillRect(QRect(0, lane.rect.top(), 3, lane.rect.height()), lane.color);
        t_painter.setPen(kText);
        t_painter.drawText(QRect(10, lane.rect.top(), kGutter - 60, lane.rect.height()), Qt::AlignVCenter | Qt::AlignLeft, lane.label);

        if(lane.name == "mix")
        {
            if(stems)
            {
                t_painter.setPen(kDimText);
                t_painter.drawText(QRect(10, lane.rect.center().y() + 6, kGutter - 14, 14), Qt::AlignLeft,
                                   m_player->isAudible(0) ? "playing" : "silent (stems)");
            }
            continue;
        }
        if(track <= 0)
            continue;
        const auto button = [&](const QRect &r, const QString &text, bool on, const QColor &onColor){
            t_painter.setPen(Qt::NoPen);
            t_painter.setBrush(on ? onColor : QColor(60, 60, 66));
            t_painter.drawRoundedRect(r, 3, 3);
            t_painter.setPen(on ? QColor(20, 20, 20) : kText);
            t_painter.drawText(r, Qt::AlignCenter, text);
        };
        button(muteRect(lane), "M", m_player->isMuted(track), QColor(240, 180, 60));
        button(soloRect(lane), "S", m_player->isSolo(track), QColor(110, 210, 120));
    }

    t_painter.setPen(kText);
    t_painter.drawText(QRect(10, m_sectionsRect.top(), kGutter - 14, m_sectionsRect.height()), Qt::AlignVCenter | Qt::AlignLeft, "Sections");

    // A header per track: what it is, how many it has; the tracks M and R add
    // to are highlighted.
    t_painter.save();
    t_painter.setClipRect(QRect(0, m_tracksRect.top(), kGutter, m_tracksRect.height()));
    t_painter.setRenderHint(QPainter::Antialiasing, true);
    for(const Track &track : std::as_const(m_tracks))
    {
        const QRect r(0, track.rect.top(), kGutter - 1, kTrack);
        const bool active = track.type == (track.span ? m_spanTrack : m_momentTrack);
        if(active)
            t_painter.fillRect(r, kActiveTrack);
        const QColor color = momentColor(track.type);
        const QRectF glyph(8, r.center().y() - 4, track.span ? 12 : 9, track.span ? 7 : 9);
        if(track.span)
            t_painter.fillRect(glyph, color);
        else
            t_painter.fillPath(diamond(glyph), color);

        t_painter.setPen(active ? Qt::white : kText);
        const QRect text(26, r.top(), kGutter - 58, r.height());
        t_painter.drawText(text, Qt::AlignVCenter | Qt::AlignLeft,
                           t_painter.fontMetrics().elidedText(displayName(track.type), Qt::ElideRight, text.width()));
        const int count = int(eventsOn(track.type).size());
        t_painter.setPen(kDimText);
        t_painter.drawText(QRect(kGutter - 32, r.top(), 26, r.height()), Qt::AlignVCenter | Qt::AlignRight,
                           count ? QString::number(count) : QString());
        if(track.type == m_spanTrack && m_recordStart >= 0.0)
        {
            t_painter.setBrush(kPlayhead);
            t_painter.setPen(Qt::NoPen);
            t_painter.drawEllipse(QPointF(kGutter - 38, r.center().y()), 3.5, 3.5);
            t_painter.setBrush(Qt::NoBrush);
        }
    }
    t_painter.restore();
    if(m_tracks.isEmpty())
    {
        t_painter.setPen(kDimText);
        t_painter.drawText(QRect(10, m_tracksRect.top() + 4, kGutter - 14, 32), Qt::AlignLeft | Qt::TextWordWrap,
                           "No tracks shown (Tracks menu)");
    }
}

void SongAnnotationView::drawSections(QPainter &t_painter)
{
    const QVector<SongSection> &sections = m_data->sections();
    for(int i = 0; i < sections.size(); ++i)
    {
        const SongSection &section = sections[i];
        const double x0 = timeToX(section.start), x1 = timeToX(section.end);
        if(x1 < kGutter || x0 > width())
            continue;
        const QRectF r(x0, m_sectionsRect.top() + 1, std::max(1.0, x1 - x0 - 1), m_sectionsRect.height() - 2);
        const bool selected = m_selectedSection == i;
        QColor fill = sectionColor(section.type);
        fill.setAlpha(selected ? 255 : 190);
        t_painter.fillRect(r, fill);
        if(selected)
        {
            t_painter.setPen(QPen(Qt::white, 1.5));
            t_painter.drawRect(r.adjusted(0.5, 0.5, -0.5, -0.5));
        }
        const QString text = displayName(section.type) + (section.label.isEmpty() ? QString() : "  " + section.label)
                             + (section.note.isEmpty() ? QString() : "  *");
        t_painter.setPen(Qt::white);
        const QRectF textRect = r.adjusted(std::max(0.0, kGutter - x0) + 5, 0, -3, 0);
        t_painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
                           t_painter.fontMetrics().elidedText(text, Qt::ElideRight, int(textRect.width())));
    }
}

void SongAnnotationView::drawTracks(QPainter &t_painter)
{
    t_painter.setRenderHint(QPainter::Antialiasing, true);
    for(int k = 0; k < m_tracks.size(); ++k)
    {
        const Track &track = m_tracks[k];
        t_painter.fillRect(QRect(kGutter, track.rect.top(), width() - kGutter, kTrack), k % 2 ? kTrackBackgroundAlt : kTrackBackground);
        const QColor color = momentColor(track.type);

        for(int index : eventsOn(track.type))
        {
            const SongEvent &event = m_data->events()[index];
            const QRectF r = itemRect(event, track);
            if(r.right() < kGutter - 6 || r.left() > width() + 6)
                continue;
            const bool selected = m_selection.contains(index);
            const bool hovered = m_hover.part == Part::Track && m_hover.index == index;
            // What the analysis found is a little fainter than what's been
            // placed or touched by hand.
            QColor fill = color;
            fill.setAlpha(selected ? 255 : event.source.isEmpty() ? 215 : 150);
            if(track.span)
            {
                t_painter.fillRect(r, selected ? fill.lighter(115) : fill.darker(hovered ? 105 : 125));
                if(selected)
                {
                    t_painter.setPen(QPen(Qt::white, 1.5));
                    t_painter.drawRect(r.adjusted(0.5, 0.5, -0.5, -0.5));
                }
                const QRectF textRect = r.adjusted(std::max(0.0, kGutter - r.left()) + 4, 0, -2, 0);
                if(!event.note.isEmpty() && textRect.width() > 10)
                {
                    t_painter.setPen(QColor(20, 20, 20));
                    t_painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
                                       t_painter.fontMetrics().elidedText(event.note, Qt::ElideRight, int(textRect.width())));
                }
            }
            else
            {
                const QPainterPath path = diamond(r);
                t_painter.fillPath(path, selected ? QColor(Qt::white) : fill);
                t_painter.setPen(QPen(selected ? fill : QColor(0, 0, 0, 150), selected ? 2 : 1));
                t_painter.drawPath(path);
                if(!event.note.isEmpty())
                {
                    t_painter.setPen(kDimText);
                    t_painter.drawText(QRectF(r.right() + 3, track.rect.top(), 140, kTrack), Qt::AlignVCenter | Qt::AlignLeft,
                                       event.note);
                }
            }
        }

        if(m_recordStart >= 0.0 && track.type == m_spanTrack)
        {
            const double a = timeToX(std::min(m_recordStart, playhead())), b = timeToX(std::max(m_recordStart, playhead()));
            const QRectF r(a, track.rect.top() + 3, std::max(2.0, b - a), kTrack - 6);
            QColor fill = color;
            fill.setAlpha(90);
            t_painter.fillRect(r, fill);
            t_painter.setPen(QPen(color, 1, Qt::DashLine));
            t_painter.drawRect(r);
        }
    }
    t_painter.setRenderHint(QPainter::Antialiasing, false);
}

// ---- Input -----------------------------------------------------------------

void SongAnnotationView::wheelEvent(QWheelEvent *t_event)
{
    const QPoint pixels = t_event->pixelDelta();
    const QPoint angle = t_event->angleDelta();
    // Over the track headers, scroll the tracks.
    if(t_event->position().x() < kGutter && m_tracksRect.contains(t_event->position().toPoint()))
    {
        scrollTracks(!pixels.isNull() ? -pixels.y() : -angle.y() / 120 * kTrack);
        t_event->accept();
        return;
    }
    if(t_event->modifiers() & Qt::ControlModifier)
    {
        // Zoom around the cursor, scaled by how far this event scrolled (the
        // same feel as the sequence editor).
        constexpr double kZoomPerNotch = 1.04;
        const double notches = !pixels.isNull() ? (pixels.y() != 0 ? pixels.y() : pixels.x()) / 40.0
                                                : (angle.y() != 0 ? angle.y() : angle.x()) / 120.0;
        const double x = std::max<double>(kGutter, t_event->position().x());
        const double anchor = xToTime(x);
        const double pps = m_pps * std::pow(kZoomPerNotch, notches);
        setView(anchor - (x - kGutter) / pps, pps);
    }
    else
    {
        double delta;
        if(!pixels.isNull())
            delta = std::abs(pixels.x()) > std::abs(pixels.y()) ? pixels.x() : pixels.y();
        else
        {
            const int a = std::abs(angle.x()) > std::abs(angle.y()) ? angle.x() : angle.y();
            delta = a / 120.0 * 40.0;
        }
        setView(m_start - delta / m_pps, m_pps);
    }
    t_event->accept();
}

bool SongAnnotationView::event(QEvent *t_event)
{
    if(t_event->type() == QEvent::NativeGesture)
    {
        auto *gesture = static_cast<QNativeGestureEvent *>(t_event);
        if(gesture->gestureType() == Qt::ZoomNativeGesture)
        {
            const double x = std::max<double>(kGutter, gesture->position().x());
            const double anchor = xToTime(x);
            const double pps = m_pps * (1.0 + gesture->value());
            setView(anchor - (x - kGutter) / pps, pps);
            return true;
        }
    }
    if(t_event->type() == QEvent::ToolTip && m_data)
    {
        auto *help = static_cast<QHelpEvent *>(t_event);
        const Hit hit = hitTest(help->pos());
        QString text;
        if(hit.part == Part::Track && hit.index >= 0)
        {
            const SongEvent &event = m_data->events()[hit.index];
            text = QString("<b>%1</b><br>%2  (bar %3)").arg(displayName(event.type), formatTime(event.time, true), barBeatAt(event.time));
            if(event.duration > 0.0)
                text += QString(" to %1  (%2 s)").arg(formatTime(event.time + event.duration, true)).arg(event.duration, 0, 'f', 2);
            if(!event.source.isEmpty())
                text += QString("<br>found by %1, confidence %2").arg(event.source).arg(event.confidence, 0, 'f', 2);
            if(!event.note.isEmpty())
                text += "<br><i>" + event.note.toHtmlEscaped() + "</i>";
        }
        else if(hit.part == Part::Sections && hit.index >= 0)
        {
            const SongSection &section = m_data->sections()[hit.index];
            text = QString("<b>%1 %2</b><br>%3 - %4").arg(displayName(section.type), section.label,
                                                          formatTime(section.start, true), formatTime(section.end, true));
            if(!section.note.isEmpty())
                text += "<br><i>" + section.note.toHtmlEscaped() + "</i>";
        }
        if(text.isEmpty())
            QToolTip::hideText();
        else
            QToolTip::showText(help->globalPos(), text, this);
        return true;
    }
    return QWidget::event(t_event);
}

void SongAnnotationView::mousePressEvent(QMouseEvent *t_event)
{
    setFocus();
    if(!m_data)
        return;
    m_pressPos = t_event->pos();
    m_pressTime = xToTime(t_event->pos().x());
    m_dragPushed = false;
    m_pressSelected = false;
    m_dragOrigin.clear();

    if(t_event->button() == Qt::MiddleButton)
    {
        m_drag = Drag::Pan;
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    if(t_event->button() != Qt::LeftButton)
        return;

    const Qt::KeyboardModifiers modifiers = t_event->modifiers();
    const bool extend = modifiers & (Qt::ShiftModifier | Qt::ControlModifier | Qt::MetaModifier);
    const Hit hit = hitTest(t_event->pos());
    if(hit.part == Part::Gutter)
    {
        if(hit.track >= 0)
        {
            setActiveTrack(m_tracks[hit.track].type);
            return;
        }
        if(hit.lane >= 0 && m_player)
        {
            const Lane &lane = m_lanes[hit.lane];
            const int track = m_player->trackIndex(lane.name);
            if(track > 0 && muteRect(lane).contains(t_event->pos()))
                m_player->setMuted(track, !m_player->isMuted(track));
            else if(track > 0 && soloRect(lane).contains(t_event->pos()))
            {
                // Solo is exclusive unless Shift adds to it.
                const bool on = !m_player->isSolo(track);
                if(!(modifiers & Qt::ShiftModifier))
                    for(int i = 1; i < m_player->trackCount(); ++i)
                        m_player->setSolo(i, false);
                m_player->setSolo(track, on);
            }
            update();
        }
        return;
    }

    m_drag = hit.drag;
    m_dragIndex = hit.index;
    m_dragTrack = hit.track;
    if(hit.track >= 0)
        setActiveTrack(m_tracks[hit.track].type);

    switch(hit.drag)
    {
    case Drag::Scrub:
        seek(m_pressTime);
        break;
    case Drag::Move:
    case Drag::SpanStart:
    case Drag::SpanEnd:
    {
        QSet<int> selection = m_selection;
        if(extend)
        {
            // Shift (or Cmd) adds to the selection, or takes one out of it.
            if(selection.contains(hit.index))
            {
                selection.remove(hit.index);
                m_drag = Drag::None;
            }
            else
                selection.insert(hit.index);
        }
        else if(selection.contains(hit.index))
            m_pressSelected = true;
        else
            selection = {hit.index};
        setSelection(selection);
        if(m_drag == Drag::None)
            break;
        // Everything selected moves together; an edge drag moves the same
        // edge of every selected span.
        for(int index : std::as_const(m_selection))
            if(m_drag == Drag::Move || m_data->events()[index].duration > 0.0)
                m_dragOrigin.append({index, m_data->events()[index]});
        m_dragEdgeIsEnd = hit.edgeIsEnd;
        break;
    }
    case Drag::Marquee:
        m_marqueeBase = extend ? m_selection : QSet<int>();
        if(!extend)
            setSelection({});
        m_marquee = QRect();
        break;
    case Drag::Paint:
        m_strokeBase = m_data->events();
        setSelection({});
        applyPaint(m_pressTime, modifiers);
        break;
    case Drag::SectionEdge:
        m_dragEdgeIsEnd = hit.edgeIsEnd;
        selectSection(hit.index);
        break;
    default:
        if(hit.part == Part::Sections && hit.index >= 0)
            selectSection(hit.index);
        else
        {
            m_selection.clear();
            selectSection(-1);
        }
        m_drag = Drag::None;
        break;
    }
}

void SongAnnotationView::mouseMoveEvent(QMouseEvent *t_event)
{
    if(!m_data)
        return;
    const double time = xToTime(t_event->pos().x());
    const Qt::KeyboardModifiers modifiers = t_event->modifiers();
    const bool moved = (t_event->pos() - m_pressPos).manhattanLength() >= 3;

    const auto beginEdit = [this](){
        if(!m_dragPushed)
        {
            pushUndo();
            m_dragPushed = true;
        }
    };

    switch(m_drag)
    {
    case Drag::Pan:
        setView(m_start - (t_event->pos().x() - m_pressPos.x()) / m_pps, m_pps);
        m_pressPos = t_event->pos();
        return;
    case Drag::Scrub:
        seek(time);
        return;
    case Drag::Move:
    {
        if((!moved && !m_dragPushed) || m_dragOrigin.isEmpty())
            return;
        beginEdit();
        // The pressed one snaps; the rest keep their distance from it.
        SongEvent pressed;
        double earliest = std::numeric_limits<double>::max();
        for(const auto &[index, origin] : std::as_const(m_dragOrigin))
        {
            if(index == m_dragIndex)
                pressed = origin;
            earliest = std::min(earliest, origin.time);
        }
        const double delta = std::max(-earliest, snapped(pressed.time + time - m_pressTime, modifiers) - pressed.time);
        for(const auto &[index, origin] : std::as_const(m_dragOrigin))
            m_data->events()[index].time = origin.time + delta;
        changed();
        return;
    }
    case Drag::SpanStart:
    case Drag::SpanEnd:
    {
        if((!moved && !m_dragPushed) || m_dragOrigin.isEmpty())
            return;
        beginEdit();
        const bool end = m_drag == Drag::SpanEnd;
        double edge = 0.0;
        for(const auto &[index, origin] : std::as_const(m_dragOrigin))
            if(index == m_dragIndex)
                edge = end ? origin.time + origin.duration : origin.time;
        const double delta = snapped(time, modifiers) - edge;
        for(const auto &[index, origin] : std::as_const(m_dragOrigin))
        {
            SongEvent &event = m_data->events()[index];
            const double originEnd = origin.time + origin.duration;
            if(end)
            {
                event.duration = std::max(0.05, origin.duration + delta);
            }
            else
            {
                event.time = std::clamp(origin.time + delta, 0.0, originEnd - 0.05);
                event.duration = originEnd - event.time;
            }
        }
        changed();
        return;
    }
    case Drag::Marquee:
    {
        if(!moved && m_marquee.isNull())
            return;
        m_marquee = QRect(m_pressPos, t_event->pos()).normalized().intersected(contentRect());
        QSet<int> selection = m_marqueeBase;
        for(const Track &track : std::as_const(m_tracks))
        {
            if(!track.rect.intersects(m_marquee) || !m_tracksRect.intersects(track.rect))
                continue;
            for(int index : eventsOn(track.type))
                if(itemRect(m_data->events()[index], track).intersects(m_marquee))
                    selection.insert(index);
        }
        setSelection(selection);
        return;
    }
    case Drag::Paint:
        applyPaint(time, modifiers);
        return;
    case Drag::SectionEdge:
    {
        if(!moved && !m_dragPushed)
            return;
        beginEdit();
        QVector<SongSection> &sections = m_data->sections();
        SongSection &section = sections[m_selectedSection];
        const double t = snapped(time, modifiers, true);
        constexpr double kMin = 0.25;
        const int i = m_selectedSection;
        if(m_dragEdgeIsEnd)
        {
            SongSection *next = i + 1 < sections.size() && std::abs(sections[i + 1].start - section.end) < 1e-3
                                ? &sections[i + 1] : nullptr;
            const double limit = next ? next->end - kMin : duration();
            section.end = std::clamp(t, section.start + kMin, limit);
            if(next)
                next->start = section.end;
        }
        else
        {
            SongSection *prev = i > 0 && std::abs(sections[i - 1].end - section.start) < 1e-3 ? &sections[i - 1] : nullptr;
            const double limit = prev ? prev->start + kMin : 0.0;
            section.start = std::clamp(t, limit, section.end - kMin);
            if(prev)
                prev->end = section.start;
        }
        changed();
        return;
    }
    default:
        break;
    }

    // Hover feedback.
    const Hit hit = hitTest(t_event->pos());
    if(hit.part != m_hover.part || hit.index != m_hover.index)
    {
        m_hover = hit;
        update();
    }
    switch(hit.drag)
    {
    case Drag::SectionEdge:
    case Drag::SpanStart:
    case Drag::SpanEnd:
        setCursor(Qt::SizeHorCursor);
        break;
    case Drag::Move:
        setCursor(Qt::OpenHandCursor);
        break;
    case Drag::Paint:
        setCursor(Qt::CrossCursor);
        break;
    default:
        unsetCursor();
        break;
    }
}

void SongAnnotationView::mouseReleaseEvent(QMouseEvent *t_event)
{
    if(!m_data)
        return;
    const Drag drag = m_drag;
    m_drag = Drag::None;
    unsetCursor();
    if(drag == Drag::Marquee)
    {
        m_marquee = QRect();
        update();
    }
    if(drag == Drag::Paint)
        m_strokeBase.clear();
    // A click on one of several selected narrows the selection to it.
    if(drag == Drag::Move && !m_dragPushed && m_pressSelected && !(t_event->modifiers() & Qt::ShiftModifier))
        setSelection({m_dragIndex});
    if(drag == Drag::SectionEdge && m_dragPushed)
        m_data->sortNotation();
    m_dragPushed = false;
    m_dragOrigin.clear();
}

void SongAnnotationView::mouseDoubleClickEvent(QMouseEvent *t_event)
{
    if(!m_data || t_event->button() != Qt::LeftButton)
        return;
    const Hit hit = hitTest(t_event->pos());
    const double time = xToTime(t_event->pos().x());
    if(hit.part == Part::Gutter && hit.track >= 0)
    {
        // A track's header: everything on it.
        const QVector<int> on = eventsOn(m_tracks[hit.track].type);
        setSelection(QSet<int>(on.cbegin(), on.cend()));
    }
    else if(hit.part == Part::Track && hit.index < 0 && m_tool == Tool::Select)
    {
        const Track &track = m_tracks[hit.track];
        const double start = snapped(time, t_event->modifiers());
        pushUndo();
        // A span starts out a bar long.
        setSelection({addEvent(track.type, start, track.span ? barLength(start) : 0.0)});
        changed();
    }
    else if(hit.part == Part::Track && hit.index >= 0)
    {
        seek(m_data->events()[hit.index].time);
    }
    else if(hit.part == Part::Sections && hit.index < 0)
    {
        addSectionAt(time);
    }
    else if(hit.part == Part::Sections && hit.index >= 0)
    {
        seek(m_data->sections()[hit.index].start);
    }
}

void SongAnnotationView::leaveEvent(QEvent *)
{
    m_hover = Hit();
    update();
}

// ---- Context menus ---------------------------------------------------------

void SongAnnotationView::eventMenu(QMenu &t_menu, int t_index)
{
    const SongEvent event = m_data->events()[t_index];
    const QList<int> selected = m_selection.values();
    const int count = int(selected.size());
    bool allSpans = true, allMoments = true;
    for(int index : selected)
    {
        const bool span = isSpanTrack(m_data->events()[index].type);
        allSpans &= span;
        allMoments &= !span;
    }
    if(count > 1)
        t_menu.addSection(QString("%1 selected").arg(count));

    QMenu *typeMenu = t_menu.addMenu("Change Type");
    typeMenu->setEnabled(allSpans || allMoments);
    for(const QByteArray &type : trackTypes())
    {
        if(isSpanTrack(type) != allSpans)
            continue;
        QAction *action = typeMenu->addAction(displayName(type), this, [this, selected, type](){
            pushUndo();
            for(int index : selected)
                m_data->events()[index].type = type;
            if(!m_visibleTypes.contains(type))
                setTrackVisible(type, true);
            setActiveTrack(type);
            changed();
        });
        action->setCheckable(true);
        action->setChecked(type == event.type);
    }
    t_menu.addAction(count > 1 ? "Edit Notes..." : "Edit Note...", this, [this, selected, t_index](){
        bool ok = false;
        const QString note = QInputDialog::getMultiLineText(this, "Note", "Why it's here, what it sounds like:",
                                                            m_data->events()[t_index].note, &ok);
        if(!ok)
            return;
        pushUndo();
        for(int index : selected)
            m_data->events()[index].note = note.trimmed();
        changed();
    });
    t_menu.addAction("Play From Here", this, [this, event](){
        seek(event.time);
        if(m_player && !m_player->isPlaying())
            m_player->play();
    });
    t_menu.addSeparator();
    const auto shortcut = [](const QString &t_text, const QKeySequence &t_key){
        return t_text + "\t" + t_key.toString(QKeySequence::NativeText);
    };
    t_menu.addAction(shortcut("Duplicate", QKeySequence(Qt::CTRL | Qt::Key_D)), this, &SongAnnotationView::duplicateSelection);
    t_menu.addAction(shortcut("Copy", QKeySequence::Copy), this, &SongAnnotationView::copySelection);
    t_menu.addAction(shortcut("Cut", QKeySequence::Cut), this, &SongAnnotationView::cutSelection);
    t_menu.addAction(shortcut(count > 1 ? QString("Delete %1").arg(count) : "Delete", QKeySequence::Delete),
                     this, &SongAnnotationView::deleteSelection);
}

void SongAnnotationView::trackMenu(QMenu &t_menu, int t_track, double t_time)
{
    const Track track = m_tracks[t_track];
    t_menu.addSection(displayName(track.type));
    if(t_time >= 0.0)
    {
        const double at = snapped(t_time, Qt::NoModifier);
        t_menu.addAction(QString("Add %1 Here").arg(displayName(track.type)), this, [this, track, at](){
            pushUndo();
            setSelection({addEvent(track.type, at, track.span ? barLength(at) : 0.0)});
            changed();
        });
        QAction *pasteHere = t_menu.addAction("Paste Here", this, [this, at](){ pasteAt(at); });
        pasteHere->setEnabled(canPaste());
        t_menu.addAction("Play From Here", this, [this, t_time](){
            seek(t_time);
            if(m_player && !m_player->isPlaying())
                m_player->play();
        });
        t_menu.addSeparator();
    }
    const QVector<int> on = eventsOn(track.type);
    t_menu.addAction("Select All in Track", this, [this, on](){ setSelection(QSet<int>(on.cbegin(), on.cend())); })
        ->setEnabled(!on.isEmpty());
    t_menu.addAction("Clear Track", this, [this, on](){
        pushUndo();
        removeEvents(QList<int>(on.cbegin(), on.cend()));
        changed();
    })->setEnabled(!on.isEmpty());
    t_menu.addAction("Hide Track", this, [this, track](){ setTrackVisible(track.type, false); });
}

void SongAnnotationView::sectionMenu(QMenu &t_menu, int t_index, double t_time)
{
    const SongSection section = m_data->sections()[t_index];
    QMenu *typeMenu = t_menu.addMenu("Type");
    for(const QByteArray &type : SongSection::sectionTypes())
    {
        QAction *action = typeMenu->addAction(displayName(type), this, [this, t_index, type](){
            pushUndo();
            m_data->sections()[t_index].type = type;
            changed();
        });
        action->setCheckable(true);
        action->setChecked(type == section.type);
    }
    t_menu.addAction("Set Label...", this, [this, t_index](){
        bool ok = false;
        const QString label = QInputDialog::getText(this, "Section Label", "Repetition letter (same letter = same music):",
                                                    QLineEdit::Normal, m_data->sections()[t_index].label, &ok);
        if(!ok)
            return;
        pushUndo();
        m_data->sections()[t_index].label = label.trimmed();
        changed();
    });
    t_menu.addAction("Edit Note...", this, [this, t_index](){
        bool ok = false;
        const QString note = QInputDialog::getMultiLineText(this, "Note", "Note:", m_data->sections()[t_index].note, &ok);
        if(!ok)
            return;
        pushUndo();
        m_data->sections()[t_index].note = note.trimmed();
        changed();
    });
    const double split = snapped(t_time, Qt::NoModifier, true);
    QAction *splitAction = t_menu.addAction("Split Here", this, [this, t_index, split](){
        pushUndo();
        SongSection second = m_data->sections()[t_index];
        second.start = split;
        m_data->sections()[t_index].end = split;
        m_data->sections().insert(t_index + 1, second);
        selectSection(t_index + 1);
        changed();
    });
    splitAction->setEnabled(split > section.start + 0.1 && split < section.end - 0.1);
    QAction *merge = t_menu.addAction("Merge with Next", this, [this, t_index](){
        pushUndo();
        QVector<SongSection> &sections = m_data->sections();
        sections[t_index].end = sections[t_index + 1].end;
        sections.removeAt(t_index + 1);
        selectSection(t_index);
        changed();
    });
    merge->setEnabled(t_index + 1 < m_data->sections().size());
    t_menu.addAction("Play From Here", this, [this, section](){
        seek(section.start);
        if(m_player && !m_player->isPlaying())
            m_player->play();
    });
    t_menu.addSeparator();
    t_menu.addAction("Delete Section", this, [this, t_index](){
        selectSection(t_index);
        deleteSelection();
    });
}

void SongAnnotationView::contextMenuEvent(QContextMenuEvent *t_event)
{
    if(!m_data)
        return;
    const Hit hit = hitTest(t_event->pos());
    const double time = xToTime(t_event->pos().x());
    QMenu menu(this);

    if(hit.part == Part::Track && hit.index >= 0)
    {
        if(!m_selection.contains(hit.index))
            setSelection({hit.index});
        eventMenu(menu, hit.index);
    }
    else if(hit.part == Part::Track)
    {
        trackMenu(menu, hit.track, time);
    }
    else if(hit.part == Part::Gutter && hit.track >= 0)
    {
        trackMenu(menu, hit.track, -1.0);
    }
    else if(hit.part == Part::Sections && hit.index >= 0)
    {
        selectSection(hit.index);
        sectionMenu(menu, hit.index, time);
    }
    else if(hit.part == Part::Sections)
    {
        menu.addAction("Add Section Here", this, [this, time](){ addSectionAt(time); });
    }
    else if(hit.part == Part::Lane || hit.part == Part::Ruler)
    {
        menu.addAction("Play From Here", this, [this, time](){
            seek(time);
            if(m_player && !m_player->isPlaying())
                m_player->play();
        });
    }
    if(!menu.isEmpty())
        menu.exec(t_event->globalPos());
}

} // namespace photon
