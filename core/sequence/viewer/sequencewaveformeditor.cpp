#include <QPainter>
#include <QMouseEvent>
#include <QToolButton>
#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>
#include <QMenu>
#include <QInputDialog>
#include <QToolTip>
#include <QContextMenuEvent>
#include <QHash>
#include <limits>
#include <algorithm>
#include <cmath>
#include "gui/songannotator/notationstyle.h"
#include "sequencewaveformeditor.h"
#include "sequence/sequence.h"
#include "sequence/cuelayer.h"
#include "audio/songdata.h"

namespace photon {

using namespace notationstyle;

namespace {

const QString kMarkerMime = QStringLiteral("application/x-photon-cue-markers");

// Markers closer than this are the same marker (a paste onto its own layer).
constexpr float kSameMarkerTolerance = 0.001f;

}

class SequenceWaveformEditor::Impl
{
public:
    enum DragMode{
        DragNone,
        DragMove,
        DragSelect
    };
    void clearMarkers();

    Sequence *sequence;
    QVector<float> otherMarkers;
    QVector<float> selectedMarkers;
    QVector<float> selectedMarkersInitial;
    CueLayer *editableLayer = nullptr;
    QVector<double> previewMarkers;
    DragMode dragMode = DragNone;
    double initialTime = 0;
    // Cmd-drag on a marker: the selection is duplicated (originals left in
    // place, the copies dragged) once the mouse has actually moved, so a
    // Cmd-click that doesn't drag leaves no stacked copy.
    bool duplicatePending = false;
    int pressX = 0;
    Range selectionRange;
    QToolButton *deleteButton = nullptr;

    // Notation lane editing (see drawNotation()). Indices into the song
    // data's sections/events; reset whenever that's replaced.
    enum NotationDrag { NotationNone, NotationMoment, NotationEdge };
    NotationDrag notationDrag = NotationNone;
    int selectedEvent = -1;
    int selectedSection = -1;
    int dragEdge = -1;
    double dragGrabOffset = 0.0;
    bool showStemChanges = true;
    // Set while this editor emits songDataChanged itself, so it doesn't
    // reset its own selection in response.
    bool ignoreSongDataChanged = false;
};

void SequenceWaveformEditor::Impl::clearMarkers()
{
    selectedMarkers.clear();
    otherMarkers.clear();
    editableLayer = sequence->editableCueLayer();
    if(editableLayer)
        otherMarkers = editableLayer->markers();
}

SequenceWaveformEditor::SequenceWaveformEditor(Sequence *t_sequence, QWidget *t_parent): WaveformWidget(t_parent),m_impl(new Impl)
{
    m_impl->sequence = t_sequence;
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);   // notation lane hover tooltips and cursors

    // The layered low/mid/high band overlay (see drawFeatureOverlay) replaces the
    // raw audio waveform as this view's primary visual.
    setShowWaveform(false);

    // Trashcan delete button, overlaid in the corner of the view - only shown while
    // markers are selected (see updateMarkerDeleteButton()), positioned on resize
    // (see positionMarkerDeleteButton()).
    m_impl->deleteButton = new QToolButton(this);
    m_impl->deleteButton->setText(QStringLiteral(u"\xD83D\xDDD1\xFE0F")); // U+1F5D1 wastebasket
    m_impl->deleteButton->setToolTip("Delete selected markers");
    m_impl->deleteButton->setAutoRaise(true);
    m_impl->deleteButton->setCursor(Qt::PointingHandCursor);
    m_impl->deleteButton->setVisible(false);
    connect(m_impl->deleteButton, &QToolButton::clicked, this, &SequenceWaveformEditor::deleteSelectedMarkers);
    positionMarkerDeleteButton();
}

SequenceWaveformEditor::~SequenceWaveformEditor()
{
    delete m_impl;
}

Sequence *SequenceWaveformEditor::sequence() const
{
    return m_impl->sequence;
}

void SequenceWaveformEditor::setSequence(Sequence *t_sequence)
{
    m_impl->sequence = t_sequence;
    if(t_sequence)
    {
        connect(m_impl->sequence, &Sequence::editableCueLayerChanged, this, &SequenceWaveformEditor::editableCueLayerChanged);
        connect(m_impl->sequence, &Sequence::cueLayerAdded, this, &SequenceWaveformEditor::layerAdded);
        connect(m_impl->sequence, &Sequence::cueLayerRemoved, this, &SequenceWaveformEditor::layerRemoved);
        connect(m_impl->sequence, &Sequence::songDataChanged, this, [this, t_sequence](){
            if(m_impl->sequence != t_sequence)
                return;
            if(!m_impl->ignoreSongDataChanged)
            {
                m_impl->selectedEvent = -1;
                m_impl->selectedSection = -1;
                m_impl->notationDrag = Impl::NotationNone;
                if(SongData *songData = t_sequence->songData(); songData && totalDuration() <= 0.0)
                    setDuration(songData->duration());
            }
            update();
            emit contentChanged();
        });

        // A sequence with no local file (e.g. built from a VirtualDJ-live capture of
        // a streaming track) has nothing to decode - frame the time axis from
        // SongData's duration instead, if it's known yet.
        if(!t_sequence->filePath().isEmpty())
            loadAudio(t_sequence->filePath());
        else if(SongData *songData = t_sequence->songData())
            setDuration(songData->duration());

        for(auto layer : m_impl->sequence->cueLayers())
        {

            connect(layer, &CueLayer::metadataChanged, this, &SequenceWaveformEditor::markersMetadataUpdated);

            if(layer->isEditable())
            {
                m_impl->editableLayer = layer;
                m_impl->otherMarkers = layer->markers();
            }
            else
            {
                connect(layer, &CueLayer::markersChanged, this, &SequenceWaveformEditor::markersUpdated);
            }
        }
    }
}


void SequenceWaveformEditor::layerAdded(photon::CueLayer* t_layer)
{
    connect(t_layer, &CueLayer::markersChanged, this, &SequenceWaveformEditor::markersUpdated);
    connect(t_layer, &CueLayer::metadataChanged, this, &SequenceWaveformEditor::markersMetadataUpdated);

}

void SequenceWaveformEditor::layerRemoved(photon::CueLayer* t_layer)
{
    disconnect(t_layer, &CueLayer::markersChanged, this, &SequenceWaveformEditor::markersUpdated);
    disconnect(t_layer, &CueLayer::metadataChanged, this, &SequenceWaveformEditor::markersMetadataUpdated);

    // The caller deletes the layer right after removing it, so nothing here may
    // keep pointing at it - including the working copy of its markers.
    if(t_layer == m_impl->editableLayer)
    {
        m_impl->editableLayer = nullptr;
        m_impl->otherMarkers.clear();
        m_impl->selectedMarkers.clear();
        m_impl->selectedMarkersInitial.clear();
        m_impl->dragMode = Impl::DragNone;
        updateMarkerDeleteButton();
    }

    update();
    emit contentChanged();
}

void SequenceWaveformEditor::editableCueLayerChanged(photon::CueLayer* t_layer)
{

    if(m_impl->editableLayer)
    {
        connect(m_impl->editableLayer, &CueLayer::markersChanged, this, &SequenceWaveformEditor::markersUpdated);
    }
    m_impl->editableLayer = t_layer;
    // A selection belongs to the layer it was made on.
    m_impl->selectedMarkers.clear();
    if(t_layer)
    {
        m_impl->otherMarkers = t_layer->markers();
        disconnect(t_layer, &CueLayer::markersChanged, this, &SequenceWaveformEditor::markersUpdated);
    }
}

void SequenceWaveformEditor::setPreviewMarkers(const QVector<double> &t_times)
{
    if(m_impl->previewMarkers.isEmpty() && t_times.isEmpty())
        return;
    m_impl->previewMarkers = t_times;
    update();
    emit contentChanged();
}

bool SequenceWaveformEditor::clipboardHasMarkers()
{
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    return mime && mime->hasFormat(kMarkerMime);
}

void SequenceWaveformEditor::copyMarkers()
{
    if(!m_impl->editableLayer)
        return;

    const QList<float> markers = m_impl->selectedMarkers.isEmpty()
                                     ? m_impl->editableLayer->markers()
                                     : m_impl->selectedMarkers;
    if(markers.isEmpty())
        return;

    // Times as plain text too, so they can be pasted into a spreadsheet.
    QStringList lines;
    for(float marker : markers)
        lines.append(QString::number(marker, 'f', 6));
    const QString text = lines.join('\n');

    auto *mime = new QMimeData;
    mime->setData(kMarkerMime, text.toUtf8());
    mime->setText(text);
    QGuiApplication::clipboard()->setMimeData(mime);
}

void SequenceWaveformEditor::cutMarkers()
{
    if(!m_impl->editableLayer)
        return;

    copyMarkers();
    if(m_impl->selectedMarkers.isEmpty())
        m_impl->otherMarkers.clear();
    m_impl->selectedMarkers.clear();
    m_impl->editableLayer->replaceMarkers(m_impl->otherMarkers);
    updateMarkerDeleteButton();
    update();
}

void SequenceWaveformEditor::pasteMarkers()
{
    if(!m_impl->editableLayer || !clipboardHasMarkers())
        return;

    const QString text = QString::fromUtf8(QGuiApplication::clipboard()->mimeData()->data(kMarkerMime));

    QList<float> pasted;
    for(const QString &line : text.split('\n', Qt::SkipEmptyParts))
    {
        bool ok = false;
        const float time = line.toFloat(&ok);
        if(ok)
            pasted.append(time);
    }
    if(pasted.isEmpty())
        return;

    // Placed at the playhead: the earliest pasted marker lands on it and the
    // rest keep their spacing. (At their copied times they'd mostly coincide
    // with the markers they were copied from and be dropped as duplicates.)
    const float shift = float(playheadTime()) - *std::min_element(pasted.cbegin(), pasted.cend());

    // Build on the layer's actual markers rather than the cached split,
    // which can be stale if they changed elsewhere. Whatever was selected
    // joins the rest; the pasted markers become the selection so they can be
    // dragged into place straight away.
    m_impl->otherMarkers = m_impl->editableLayer->markers();
    m_impl->selectedMarkers.clear();

    for(float marker : pasted)
    {
        const float time = marker + shift;
        const bool exists = std::any_of(m_impl->otherMarkers.cbegin(), m_impl->otherMarkers.cend(),
                                        [time](float other){ return std::abs(other - time) < kSameMarkerTolerance; });
        if(!exists)
            m_impl->selectedMarkers.append(time);
    }

    m_impl->editableLayer->replaceMarkers(m_impl->selectedMarkers + m_impl->otherMarkers);
    m_impl->editableLayer->sort();
    updateMarkerDeleteButton();
    update();
}

void SequenceWaveformEditor::markersUpdated(photon::CueLayer*)
{
    update();
    // update() alone is a no-op while this widget is hidden behind a channel
    // effect's curve editor (see EffectEditorViewer::setBackgroundWaveform) -
    // this is what tells that view to repaint from the fresh content instead.
    emit contentChanged();
}

void SequenceWaveformEditor::markersMetadataUpdated(photon::CueLayer*)
{
    update();
    emit contentChanged();
}

void SequenceWaveformEditor::drawFeatureOverlay(QPainter &t_painter)
{
    SongData *songData = m_impl->sequence->songData();

    // Low/mid/high (local-file analysis) are peak-tracked, so each is a real
    // band-limited waveform rather than a smoothed energy curve; stem levels
    // (VirtualDJ live capture) are VDJ's own reported values, drawn the same way.
    // Whichever set a given sequence actually has populated is what renders - a
    // sequence normally has one or the other, not both. Mirrored around the
    // vertical centre like a normal audio waveform and layered semi-transparently,
    // inspired by VirtualDJ's stacked multi-band/stem waveform.
    static const struct { QByteArray id; QColor color; } kBands[] = {
        { SongData::FeatureLow,    QColor(40, 130, 200, 130) },
        { SongData::FeatureMid,    QColor(80, 190, 230, 130) },
        { SongData::FeatureHigh,   QColor(150, 230, 255, 140) },
        { SongData::FeatureVocal,  QColor(230, 100, 190, 140) },
        { SongData::FeatureInstru, QColor(80, 190, 230, 130) },
        { SongData::FeatureBass,   QColor(40, 100, 200, 140) },
        { SongData::FeatureKick,   QColor(255, 150, 60, 150) },
        { SongData::FeatureHiHat,  QColor(200, 240, 255, 130) },
    };

    const int centreY = height() / 2;
    const int halfHeight = height() / 2;

    for(const auto &band : kBands)
    {
        const FeatureTrack *track = songData->feature(band.id);
        if(!track || track->isEmpty())
            continue;

        for(int x = 0; x < width(); ++x)
        {
            const double tLeft = xToTime(x);
            const double tRight = xToTime(x + 1);

            float lo, hi;
            if(!track->rangeBetween(tLeft, tRight, lo, hi))
                continue;

            // Peak values are non-negative; hi is this column's loudest instant in
            // the band. Mirror it around the centre for a symmetric waveform look.
            const float peak = std::clamp(hi, 0.0f, 1.0f);
            const int span = static_cast<int>(peak * halfHeight);
            t_painter.fillRect(x, centreY - span, 1, std::max(1, span * 2), band.color);
        }
    }
}

void SequenceWaveformEditor::paintEvent(QPaintEvent *t_event)
{
    WaveformWidget::paintEvent(t_event);

    if(!m_impl->sequence)
        return;

    QPainter painter{this};

    // The cue grid, as an alternating background tint rather than a row of
    // ticks: every other cue-to-cue interval (across every visible cue
    // layer, merged and sorted) gets a subtle highlight, the ones in between
    // stay the plain background, so cue-defined sections read as a pulse
    // behind the waveform instead of competing with it for the view's
    // height. Drawn before the feature overlay (whose bands are largely
    // semi-transparent) so it shows through rather than getting hidden
    // underneath. Note this reads live off each CueLayer's own markers, so a
    // marker being dragged right now already moves this tint with it.
    {
        QVector<double> cueTimes;
        for(auto cueLayer : m_impl->sequence->cueLayers())
        {
            if(!cueLayer->isVisible())
                continue;
            for(float marker : cueLayer->markers())
                cueTimes.append(marker);
        }
        std::sort(cueTimes.begin(), cueTimes.end());

        // An odd cue count would otherwise leave the last one with no partner
        // to close its interval, so it and everything after it just never
        // got tinted - extend it to the edge of what's visible instead, so
        // the alternation carries through the last cue rather than quietly
        // stopping there.
        if(cueTimes.size() % 2 != 0)
            cueTimes.append(visibleRange().end);

        static const QColor kCueTint(255, 255, 255, 18);
        for(int i = 0; i + 1 < cueTimes.size(); i += 2)
        {
            const double startTime = cueTimes[i];
            const double endTime = cueTimes[i + 1];
            if(endTime < visibleRange().start || startTime > visibleRange().end)
                continue;

            const double xd1 = timeToX(startTime);
            const double xd2 = timeToX(endTime);
            if(!std::isfinite(xd1) || !std::isfinite(xd2))
                continue;

            // Clamp before converting to int - see the note on drawTick() below.
            const int x1 = static_cast<int>(std::clamp(xd1, -1.0e6, 1.0e6));
            const int x2 = static_cast<int>(std::clamp(xd2, -1.0e6, 1.0e6));
            painter.fillRect(x1, 0, x2 - x1, height(), kCueTint);
        }
    }

    if(m_impl->sequence->songData())
    {
        drawFeatureOverlay(painter);
        drawNotation(painter);
    }

    if(m_impl->dragMode == Impl::DragSelect)
    {
        auto x1 = timeToX(m_impl->selectionRange.start);
        auto x2 = timeToX(m_impl->selectionRange.end);

        painter.fillRect(x1,0,x2 - x1,height(),QColor(255,255,255,50));
    }

    // Short ticks along the top edge for cue-layer markers, rather than
    // full-height lines, so they don't compete with the band overlay for the
    // whole view's vertical space. Hit-testing in mousePressEvent/mouseMoveEvent
    // still treats the full column as clickable, so editing behaviour is
    // unchanged even though only a thin strip is drawn.
    const int tickHeight = 8;
    const int tickWidth = 4;
    auto drawTick = [&](double t_time, const QColor &t_color) {
        if(!visibleRange().contains(t_time))
            return;
        const double xd = timeToX(t_time);
        if(!std::isfinite(xd))
            return;
        // Clamp before converting to int: timeToX() can be handed extreme beat data
        // from an external producer (e.g. a VDJ-live capture that briefly saw a
        // stale/garbage bpm reading), and QRect's checked-integer arithmetic asserts
        // fatally on overflow rather than silently wrapping or clipping.
        const int x = static_cast<int>(std::clamp(xd, -1.0e6, 1.0e6));
        painter.fillRect(x - tickWidth / 2, 0, tickWidth, tickHeight, t_color);
    };

    for(auto cueLayer : m_impl->sequence->cueLayers())
    {
        if(!cueLayer->isVisible())
            continue;
        for(auto marker : cueLayer->markers())
            drawTick(marker, cueLayer->color());
    }

    for(auto marker : m_impl->otherMarkers)
    {
        if(m_impl->editableLayer && !m_impl->editableLayer->isVisible())
            continue;
        drawTick(marker, m_impl->editableLayer ? m_impl->editableLayer->color() : Qt::red);
    }

    // Selected markers are always a subset of the editable layer's own
    // markers (see mousePressEvent/mouseMoveEvent) - same visibility rule as
    // otherMarkers above, or hiding a layer mid-selection left its selected
    // ticks stuck on screen.
    if(!m_impl->editableLayer || m_impl->editableLayer->isVisible())
    {
        for(auto marker : m_impl->selectedMarkers)
            drawTick(marker, Qt::cyan);
    }

    // Preview markers run the full height, dashed, so they read as "not added
    // yet" and can be lined up against the existing ticks and the waveform.
    if(!m_impl->previewMarkers.isEmpty())
    {
        QPen pen(QColor(255, 200, 40, 220));
        pen.setStyle(Qt::DashLine);
        painter.setPen(pen);
        const Range visible = visibleRange();
        for(double time : m_impl->previewMarkers)
        {
            if(time < visible.start || time > visible.end)
                continue;
            const double xd = timeToX(time);
            if(!std::isfinite(xd))
                continue;
            const int x = static_cast<int>(std::clamp(xd, -1.0e6, 1.0e6));
            painter.drawLine(x, 0, x, height());
        }
    }
}

void SequenceWaveformEditor::keyPressEvent(QKeyEvent *t_key)
{
    WaveformWidget::keyPressEvent(t_key);

    if(t_key->matches(QKeySequence::Cut))
        cutMarkers();
    else if(t_key->matches(QKeySequence::Copy))
        copyMarkers();
    else if(t_key->matches(QKeySequence::Paste))
        pasteMarkers();
    else if(t_key->key() == Qt::Key_Delete || t_key->key() == Qt::Key_Backspace)
    {
        // A selected moment goes first; markers otherwise.
        SongData *data = m_impl->sequence ? m_impl->sequence->songData() : nullptr;
        if(data && m_impl->selectedEvent >= 0 && m_impl->selectedEvent < data->events().size())
        {
            data->events().removeAt(m_impl->selectedEvent);
            m_impl->selectedEvent = -1;
            notationEdited();
        }
        else
            deleteSelectedMarkers();
    }
    else if(t_key->key() == Qt::Key_Insert)
    {
        if(m_impl->editableLayer)
        {
            m_impl->otherMarkers.append(playheadTime());
            m_impl->editableLayer->addMarkers(m_impl->otherMarkers);
            m_impl->editableLayer->sort();
        }
        update();
    }
}

void SequenceWaveformEditor::mousePressEvent(QMouseEvent *t_event)
{
    WaveformWidget::mousePressEvent(t_event);

    if(m_impl->sequence && notationPress(t_event))
        return;

    auto x = t_event->pos().x();
    auto time = xToTime(t_event->pos().x());
    m_impl->initialTime = time;
    m_impl->pressX = x;
    m_impl->duplicatePending = false;

    auto hitIndex = [this, x](const QVector<float> &t_markers) {
        for(int i = 0; i < t_markers.size(); ++i)
        {
            if(!visibleRange().contains(t_markers[i]))
                continue;
            const auto markerX = timeToX(t_markers[i]);
            if(x >= markerX && x <= markerX + 2)
                return i;
        }
        return -1;
    };

    // Cmd on a marker: duplicate-drag the selection (or just that marker,
    // added to the selection with Shift). Cmd on empty waveform still adds a
    // marker, below.
    if((t_event->modifiers() & Qt::ControlModifier) && m_impl->editableLayer)
    {
        bool onMarker = hitIndex(m_impl->selectedMarkers) >= 0;
        if(!onMarker)
        {
            const int other = hitIndex(m_impl->otherMarkers);
            if(other >= 0)
            {
                const float marker = m_impl->otherMarkers[other];
                if(!(t_event->modifiers() & Qt::ShiftModifier))
                    m_impl->clearMarkers();
                m_impl->otherMarkers.removeOne(marker);
                m_impl->selectedMarkers.append(marker);
                updateMarkerDeleteButton();
                onMarker = true;
            }
        }
        if(onMarker)
        {
            m_impl->dragMode = Impl::DragMove;
            m_impl->selectedMarkersInitial = m_impl->selectedMarkers;
            m_impl->duplicatePending = true;
            update();
            return;
        }
    }

    if(t_event->modifiers() & Qt::ControlModifier)
    {


        if(m_impl->editableLayer)
        {
            m_impl->editableLayer->insertMarker(time);
            // Keep the hit-testing cache in sync too, or this marker won't be
            // selectable/draggable until something else (e.g. clearMarkers())
            // happens to refresh it from the layer.
            m_impl->otherMarkers.append(time);
        }
        qDebug() << "Add" << time;
        update();
        return;

    }

    if(!m_impl->selectedMarkers.isEmpty())
    {
        for(auto it = m_impl->selectedMarkers.cbegin(); it != m_impl->selectedMarkers.cend(); ++it)
        {
            if(visibleRange().contains(*it))
            {
                auto markerX = timeToX(*it);
                if(x >= markerX && x <= markerX + 2)
                {
                    m_impl->dragMode = Impl::DragMove;
                    m_impl->selectedMarkersInitial = m_impl->selectedMarkers;
                    return;
                }
            }
        }
    }


    if(!(t_event->modifiers() & Qt::ShiftModifier))
    {
        m_impl->clearMarkers();
        updateMarkerDeleteButton();
    }

    for(auto it = m_impl->otherMarkers.cbegin(); it != m_impl->otherMarkers.cend(); ++it)
    {
        if(visibleRange().contains(*it))
        {
            auto markerX = timeToX(*it);
            if(x >= markerX && x <= markerX + 2)
            {


                m_impl->selectedMarkers.append(*it);
                m_impl->otherMarkers.erase(it);
                m_impl->dragMode = Impl::DragMove;
                m_impl->selectedMarkersInitial = m_impl->selectedMarkers;
                updateMarkerDeleteButton();
                return;
            }
        }
    }



    m_impl->selectionRange.start = time;
    m_impl->selectionRange.end = time;

    if(!(t_event->modifiers() & Qt::ShiftModifier))
    {
        m_impl->clearMarkers();
        updateMarkerDeleteButton();
    }

    m_impl->dragMode = Impl::DragSelect;
}

void SequenceWaveformEditor::mouseMoveEvent(QMouseEvent *t_event)
{
    WaveformWidget::mouseMoveEvent(t_event);

    if(m_impl->sequence && notationMove(t_event))
        return;
    if(m_impl->sequence && !(t_event->buttons() & Qt::LeftButton) && m_impl->sequence->songData()->hasNotation()
       && (momentRowRect().contains(t_event->pos()) || sectionRowRect().contains(t_event->pos())))
    {
        notationHover(t_event);
        return;
    }

    auto x = t_event->pos().x();
    double time = xToTime(t_event->pos().x());
    double deltaTime = time - m_impl->initialTime;

    if(t_event->buttons() & Qt::LeftButton)
    {

        if(m_impl->dragMode == Impl::DragMove)
        {
            if(m_impl->duplicatePending)
            {
                // Not a drag yet: leave everything where it is.
                if(std::abs(x - m_impl->pressX) < 3)
                    return;
                // Leave copies of the originals behind; the selection (now
                // the duplicates) is what moves.
                m_impl->otherMarkers.append(m_impl->selectedMarkersInitial);
                m_impl->duplicatePending = false;
            }

            m_impl->selectedMarkers = m_impl->selectedMarkersInitial;
            for(auto &marker : m_impl->selectedMarkers)
            {
                marker += deltaTime;
            }

            if(m_impl->editableLayer)
            {
                m_impl->editableLayer->replaceMarkers(m_impl->selectedMarkers + m_impl->otherMarkers);
                m_impl->editableLayer->sort();
            }
            update();
        }
        else if(m_impl->dragMode == Impl::DragSelect)
        {
            m_impl->selectionRange.start = std::min(time, m_impl->initialTime);
            m_impl->selectionRange.end = std::max(time, m_impl->initialTime);
            update();
        }

    }
    else
    {
        if(m_impl->editableLayer)
        {
            for(auto marker : m_impl->editableLayer->markers())
            {
                auto markerX = timeToX(marker);
                if(x >= markerX && x <= markerX + 2)
                {
                    setCursor(Qt::SplitHCursor);
                    return;
                }
            }

        }
        setCursor(Qt::ArrowCursor);
    }




}

void SequenceWaveformEditor::mouseReleaseEvent(QMouseEvent *t_event)
{
    WaveformWidget::mouseReleaseEvent(t_event);

    if(m_impl->sequence && notationRelease(t_event))
        return;

    if(m_impl->dragMode == Impl::DragSelect)
    {
        for(auto it = m_impl->otherMarkers.begin(); it != m_impl->otherMarkers.end();)
        {
            if(m_impl->selectionRange.contains(*it))
            {
                m_impl->selectedMarkers.append(*it);
                it = m_impl->otherMarkers.erase(it);
                continue;
            }
            ++it;
        }
        updateMarkerDeleteButton();
        update();
    }


    m_impl->dragMode = Impl::DragNone;
    m_impl->duplicatePending = false;
}

void SequenceWaveformEditor::deleteSelectedMarkers()
{
    if(m_impl->selectedMarkers.isEmpty())
        return;

    m_impl->selectedMarkers.clear();
    if(m_impl->editableLayer)
    {
        m_impl->editableLayer->replaceMarkers(m_impl->otherMarkers);
        m_impl->editableLayer->sort();
    }
    updateMarkerDeleteButton();
    update();
}

void SequenceWaveformEditor::updateMarkerDeleteButton()
{
    m_impl->deleteButton->setVisible(!m_impl->selectedMarkers.isEmpty());
}

void SequenceWaveformEditor::positionMarkerDeleteButton()
{
    const int margin = 4;
    const QSize hint = m_impl->deleteButton->sizeHint();
    m_impl->deleteButton->move(width() - hint.width() - margin, margin);
}

void SequenceWaveformEditor::resizeEvent(QResizeEvent *t_event)
{
    WaveformWidget::resizeEvent(t_event);
    positionMarkerDeleteButton();
}

// ---- Notation lane ---------------------------------------------------------

namespace {

constexpr int kSectionRowHeight = 18;
constexpr int kMomentRowHeight = 16;
constexpr int kEdgeGrab = 4;      // px either side of a section edge
constexpr int kMomentGrab = 5;    // px either side of a moment

QString formatTime(double t_seconds)
{
    const int total = int(std::floor(t_seconds));
    return QString("%1:%2.%3").arg(total / 60).arg(total % 60, 2, 10, QChar('0'))
                              .arg(int((t_seconds - total) * 10));
}

int clampX(double t_x)
{
    return static_cast<int>(std::clamp(std::isfinite(t_x) ? t_x : 0.0, -1.0e6, 1.0e6));
}

} // namespace

QRect SequenceWaveformEditor::sectionRowRect() const
{
    return QRect(0, height() - kSectionRowHeight, width(), kSectionRowHeight);
}

QRect SequenceWaveformEditor::momentRowRect() const
{
    return QRect(0, height() - kSectionRowHeight - kMomentRowHeight, width(), kMomentRowHeight);
}

double SequenceWaveformEditor::snapped(double t_time, bool t_toBars, Qt::KeyboardModifiers t_modifiers) const
{
    if(t_modifiers & Qt::AltModifier)
        return t_time;
    const BeatGrid &grid = m_impl->sequence->songData()->beats();
    const QVector<double> &beats = grid.beats();
    if(beats.isEmpty())
        return t_time;

    const int perBar = std::max(1, grid.beatsPerBar());
    double best = t_time;
    double bestDistance = std::numeric_limits<double>::max();
    for(int i = 0; i < beats.size(); ++i)
    {
        if(t_toBars && (i + grid.barStartOffset()) % perBar != 0)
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

int SequenceWaveformEditor::momentAt(const QPoint &t_pos) const
{
    if(!momentRowRect().contains(t_pos))
        return -1;
    const QVector<SongEvent> &events = m_impl->sequence->songData()->events();
    int best = -1;
    double bestDistance = kMomentGrab + 1;
    for(int i = 0; i < events.size(); ++i)
    {
        const SongEvent &event = events[i];
        if(isInstrument(event.type) || (isStemPresence(event.type) && !m_impl->showStemChanges))
            continue;
        const double x1 = timeToX(event.time);
        const double x2 = timeToX(event.time + event.duration);
        double distance = std::abs(t_pos.x() - x1);
        if(event.duration > 0.0 && t_pos.x() >= x1 && t_pos.x() <= x2)
            distance = std::min(distance, 2.0);   // inside a span, but the start marker wins
        if(distance < bestDistance)
        {
            bestDistance = distance;
            best = i;
        }
    }
    return best;
}

int SequenceWaveformEditor::sectionEdgeAt(const QPoint &t_pos) const
{
    if(!sectionRowRect().contains(t_pos))
        return -1;
    const QVector<SongSection> &sections = m_impl->sequence->songData()->sections();
    for(int i = 0; i < sections.size(); ++i)
    {
        if(std::abs(t_pos.x() - timeToX(sections[i].start)) <= kEdgeGrab)
            return i;
    }
    if(!sections.isEmpty() && std::abs(t_pos.x() - timeToX(sections.last().end)) <= kEdgeGrab)
        return int(sections.size());
    return -1;
}

void SequenceWaveformEditor::drawNotation(QPainter &t_painter)
{
    SongData *data = m_impl->sequence->songData();
    if(!data->hasNotation())
        return;

    const Range visible = visibleRange();
    const QRect sectionRow = sectionRowRect();
    const QRect momentRow = momentRowRect();
    t_painter.fillRect(momentRow.united(sectionRow), QColor(0, 0, 0, 120));

    // Sections: coloured blocks, "Chorus B", the selected one outlined.
    QFont font = t_painter.font();
    font.setPixelSize(11);
    t_painter.setFont(font);
    const QVector<SongSection> &sections = data->sections();
    for(int i = 0; i < sections.size(); ++i)
    {
        const SongSection &section = sections[i];
        if(section.end < visible.start || section.start > visible.end)
            continue;
        const int x1 = clampX(timeToX(section.start));
        const int x2 = clampX(timeToX(section.end));
        const QRect block(x1, sectionRow.top() + 1, std::max(1, x2 - x1), sectionRow.height() - 2);
        QColor fill = sectionColor(section.type);
        fill.setAlpha(i == m_impl->selectedSection ? 235 : 185);
        t_painter.fillRect(block, fill);
        t_painter.fillRect(x1, block.top(), 1, block.height(), QColor(0, 0, 0, 160));
        if(i == m_impl->selectedSection)
        {
            t_painter.setPen(QPen(Qt::white, 1));
            t_painter.drawRect(block.adjusted(0, 0, -1, -1));
        }

        if(block.width() > 14)
        {
            QString text = displayName(section.type);
            if(!section.label.isEmpty())
                text += "  " + section.label;
            if(!section.note.isEmpty())
                text += "  ✎";   // pencil: has a note
            const QRect textRect = block.adjusted(4, 0, -3, 0);
            t_painter.setPen(QColor(255, 255, 255, 230));
            t_painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
                               t_painter.fontMetrics().elidedText(text, Qt::ElideRight, textRect.width()));
        }
    }

    // Moments: spans as bars, points as down-pointing flags. Stem changes are
    // short ticks along the bottom of the row; low confidence is fainter.
    const QVector<SongEvent> &events = data->events();
    t_painter.setRenderHint(QPainter::Antialiasing, true);
    for(int i = 0; i < events.size(); ++i)
    {
        const SongEvent &event = events[i];
        if(isInstrument(event.type))
            continue;
        const bool stem = isStemPresence(event.type);
        if(stem && !m_impl->showStemChanges)
            continue;
        if(event.time + event.duration < visible.start || event.time > visible.end)
            continue;

        QColor color = momentColor(event.type);
        color.setAlpha(int(255 * std::clamp(0.35f + 0.65f * event.confidence, 0.35f, 1.0f)));
        const bool selected = i == m_impl->selectedEvent;
        const int x = clampX(timeToX(event.time));

        if(stem)
        {
            // A thin bar along the bottom of the row for where it plays,
            // vocals above drums above bass.
            color.setAlpha(150);
            const int row = event.type.startsWith("vocal") ? 2 : event.type.startsWith("drum") ? 1 : 0;
            const int x2 = clampX(timeToX(event.time + event.duration));
            t_painter.fillRect(x, momentRow.bottom() - 2 - 3 * row, std::max(2, x2 - x), 2, color);
            continue;
        }

        if(event.duration > 0.0)
        {
            const int x2 = clampX(timeToX(event.time + event.duration));
            QColor span = color;
            span.setAlpha(span.alpha() / 2);
            t_painter.fillRect(QRect(x, momentRow.center().y() - 2, std::max(1, x2 - x), 5), span);
        }

        const int size = event.type == "drop" ? 6 : 4;
        const int top = momentRow.top() + 2;
        const QPolygon flag({QPoint(x - size, top), QPoint(x + size, top), QPoint(x, top + size + 4)});
        t_painter.setPen(selected ? QPen(Qt::white, 1.5) : QPen(QColor(0, 0, 0, 160), 1));
        t_painter.setBrush(color);
        t_painter.drawPolygon(flag);
    }
    t_painter.setRenderHint(QPainter::Antialiasing, false);
    t_painter.setBrush(Qt::NoBrush);
}

void SequenceWaveformEditor::notationHover(QMouseEvent *t_event)
{
    SongData *data = m_impl->sequence->songData();
    const QPoint pos = t_event->pos();

    if(sectionEdgeAt(pos) >= 0 || momentAt(pos) >= 0)
        setCursor(Qt::SplitHCursor);
    else
        setCursor(Qt::ArrowCursor);

    QString tip;
    if(const int index = momentAt(pos); index >= 0)
    {
        const SongEvent &event = data->events()[index];
        tip = QString("<b>%1</b> at %2").arg(displayName(event.type), formatTime(event.time));
        if(event.duration > 0.0)
            tip += QString(", %1 s").arg(event.duration, 0, 'f', 1);
        if(!event.source.isEmpty())
            tip += QString("<br>%1, confidence %2").arg(event.source).arg(event.confidence, 0, 'f', 2);
        if(!event.note.isEmpty())
            tip += "<br>" + event.note.toHtmlEscaped();
    }
    else if(sectionRowRect().contains(pos))
    {
        const int index = data->sectionIndexAt(xToTime(pos.x()));
        if(index >= 0)
        {
            const SongSection &section = data->sections()[index];
            tip = QString("<b>%1 %2</b>  %3 - %4<br>Energy %5")
                      .arg(displayName(section.type), section.label, formatTime(section.start), formatTime(section.end))
                      .arg(section.energy, 0, 'f', 2);
            if(!section.instruments.isEmpty())
                tip += "<br>" + section.instruments.join(", ");
            if(!section.note.isEmpty())
                tip += "<br>" + section.note.toHtmlEscaped();
        }
    }

    if(tip.isEmpty())
        QToolTip::hideText();
    else
        QToolTip::showText(t_event->globalPosition().toPoint(), tip, this);
}

bool SequenceWaveformEditor::notationPress(QMouseEvent *t_event)
{
    SongData *data = m_impl->sequence->songData();
    const QPoint pos = t_event->pos();
    if(!data->hasNotation() || !(momentRowRect().contains(pos) || sectionRowRect().contains(pos)))
        return false;
    if(t_event->button() != Qt::LeftButton)
        return true;   // the lane's own; a right click opens its menu

    m_impl->selectedEvent = -1;
    m_impl->selectedSection = -1;
    m_impl->notationDrag = Impl::NotationNone;

    if(const int moment = momentAt(pos); moment >= 0)
    {
        m_impl->selectedEvent = moment;
        m_impl->notationDrag = Impl::NotationMoment;
        m_impl->dragGrabOffset = xToTime(pos.x()) - data->events()[moment].time;
    }
    else if(const int edge = sectionEdgeAt(pos); edge >= 0)
    {
        m_impl->dragEdge = edge;
        m_impl->notationDrag = Impl::NotationEdge;
    }
    else if(sectionRowRect().contains(pos))
    {
        m_impl->selectedSection = data->sectionIndexAt(xToTime(pos.x()));
        // Clicking a section puts the playhead at its start.
        if(m_impl->selectedSection >= 0)
            emit seekRequested(data->sections()[m_impl->selectedSection].start);
    }
    update();
    emit contentChanged();
    return true;
}

bool SequenceWaveformEditor::notationMove(QMouseEvent *t_event)
{
    if(m_impl->notationDrag == Impl::NotationNone)
        return false;

    SongData *data = m_impl->sequence->songData();
    const double time = xToTime(t_event->pos().x());

    if(m_impl->notationDrag == Impl::NotationMoment && m_impl->selectedEvent >= 0 && m_impl->selectedEvent < data->events().size())
    {
        SongEvent &event = data->events()[m_impl->selectedEvent];
        event.time = std::max(0.0, snapped(time - m_impl->dragGrabOffset, false, t_event->modifiers()));
    }
    else if(m_impl->notationDrag == Impl::NotationEdge)
    {
        // The edge between section edge-1 (its end) and section edge (its
        // start) moves together when they touch; it can't cross either one.
        QVector<SongSection> &sections = data->sections();
        const int edge = m_impl->dragEdge;
        SongSection *right = edge < sections.size() ? &sections[edge] : nullptr;
        SongSection *left = edge > 0 ? &sections[edge - 1] : nullptr;
        if(left && right && std::abs(left->end - right->start) > 0.01)
            left = nullptr;   // a gap: only this section's own start moves

        double t = snapped(time, true, t_event->modifiers());
        // With a gap before it, a start stops at the previous section's end.
        const double minimum = left ? left->start + 0.1 : (edge > 0 ? sections[edge - 1].end : 0.0);
        const double maximum = right ? right->end - 0.1 : std::max({totalDuration(), data->duration(), time});
        t = std::clamp(t, minimum, std::max(minimum, maximum));
        if(right)
            right->start = t;
        if(left)
            left->end = t;   // also the last section's end, when edge is past them all
    }
    update();
    emit contentChanged();
    return true;
}

bool SequenceWaveformEditor::notationRelease(QMouseEvent *)
{
    if(m_impl->notationDrag == Impl::NotationNone)
        return false;

    // Keep the dragged moment selected through the re-sort.
    SongData *data = m_impl->sequence->songData();
    SongEvent moved;
    const bool hadMoment = m_impl->notationDrag == Impl::NotationMoment && m_impl->selectedEvent >= 0;
    if(hadMoment)
        moved = data->events()[m_impl->selectedEvent];
    m_impl->notationDrag = Impl::NotationNone;
    data->sortNotation();
    if(hadMoment)
    {
        const QVector<SongEvent> &events = data->events();
        for(int i = 0; i < events.size(); ++i)
            if(events[i].time == moved.time && events[i].type == moved.type)
                m_impl->selectedEvent = i;
    }
    notationEdited();
    return true;
}

void SequenceWaveformEditor::notationEdited()
{
    m_impl->ignoreSongDataChanged = true;
    emit m_impl->sequence->songDataChanged();
    m_impl->ignoreSongDataChanged = false;
    update();
    emit contentChanged();
}

void SequenceWaveformEditor::contextMenuEvent(QContextMenuEvent *t_event)
{
    if(!m_impl->sequence || !(momentRowRect().contains(t_event->pos()) || sectionRowRect().contains(t_event->pos())))
    {
        WaveformWidget::contextMenuEvent(t_event);
        return;
    }

    SongData *data = m_impl->sequence->songData();
    const double time = xToTime(t_event->pos().x());
    const int moment = momentAt(t_event->pos());
    const int section = moment < 0 ? data->sectionIndexAt(time) : -1;

    QMenu menu(this);
    auto askNote = [this](const QString &t_current, QString *t_out) {
        bool ok = false;
        const QString text = QInputDialog::getMultiLineText(this, "Note", "Note for the show designer:", t_current, &ok);
        if(ok)
            *t_out = text.trimmed();
        return ok;
    };

    if(moment >= 0)
    {
        const SongEvent event = data->events()[moment];
        menu.addSection(QString("%1 at %2").arg(displayName(event.type), formatTime(event.time)));
        QMenu *typeMenu = menu.addMenu("Type");
        for(const QByteArray &type : SongEvent::eventTypes())
        {
            QAction *action = typeMenu->addAction(displayName(type), this, [this, data, moment, type](){
                data->events()[moment].type = type;
                notationEdited();
            });
            action->setCheckable(true);
            action->setChecked(type == event.type);
        }
        menu.addAction("Edit Note...", this, [this, data, moment, askNote](){
            if(askNote(data->events()[moment].note, &data->events()[moment].note))
                notationEdited();
        });
        menu.addAction("Delete Moment", this, [this, data, moment](){
            data->events().removeAt(moment);
            m_impl->selectedEvent = -1;
            notationEdited();
        });
        menu.addSeparator();
    }
    else if(section >= 0)
    {
        const SongSection current = data->sections()[section];
        menu.addSection(QString("%1 %2").arg(displayName(current.type), current.label));
        QMenu *typeMenu = menu.addMenu("Type");
        for(const QByteArray &type : SongSection::sectionTypes())
        {
            QAction *action = typeMenu->addAction(displayName(type), this, [this, data, section, type](){
                data->sections()[section].type = type;
                notationEdited();
            });
            action->setCheckable(true);
            action->setChecked(type == current.type);
        }
        menu.addAction("Set Label...", this, [this, data, section](){
            bool ok = false;
            const QString label = QInputDialog::getText(this, "Section Label",
                "Letter for this part (sections that repeat share one):", QLineEdit::Normal,
                data->sections()[section].label, &ok);
            if(ok)
            {
                data->sections()[section].label = label.trimmed();
                notationEdited();
            }
        });
        menu.addAction("Edit Note...", this, [this, data, section, askNote](){
            if(askNote(data->sections()[section].note, &data->sections()[section].note))
                notationEdited();
        });
        menu.addSeparator();
        const double splitTime = snapped(time, true, QGuiApplication::queryKeyboardModifiers());
        QAction *split = menu.addAction("Split Here", this, [this, data, section, splitTime](){
            SongSection second = data->sections()[section];
            data->sections()[section].end = splitTime;
            second.start = splitTime;
            data->sections().insert(section + 1, second);
            notationEdited();
        });
        split->setEnabled(splitTime > current.start + 0.1 && splitTime < current.end - 0.1);
        QAction *merge = menu.addAction("Merge with Next", this, [this, data, section](){
            data->sections()[section].end = data->sections()[section + 1].end;
            data->sections().removeAt(section + 1);
            m_impl->selectedSection = -1;
            notationEdited();
        });
        merge->setEnabled(section + 1 < data->sections().size());
        menu.addAction("Delete Section", this, [this, data, section](){
            data->sections().removeAt(section);
            m_impl->selectedSection = -1;
            notationEdited();
        });
        menu.addSeparator();
    }

    // Adding, at the clicked time.
    QMenu *addMenu = menu.addMenu("Add Moment Here");
    const double momentTime = snapped(time, false, QGuiApplication::queryKeyboardModifiers());
    for(const QByteArray &type : SongEvent::eventTypes())
    {
        addMenu->addAction(displayName(type), this, [this, data, momentTime, type](){
            SongEvent event;
            event.time = momentTime;
            event.type = type;
            // Spans start out a bar long.
            const BeatGrid &grid = data->beats();
            if(isSpanType(type))
            {
                const int beat = std::max(0, grid.beatIndexBefore(momentTime + 1e-3));
                const int target = beat + std::max(1, grid.beatsPerBar());
                event.duration = target < grid.count() ? grid.beats()[target] - momentTime : 2.0;
            }
            data->events().append(event);
            data->sortNotation();
            m_impl->selectedEvent = -1;
            notationEdited();
        });
    }
    if(section < 0 && moment < 0)
    {
        // Fills the gap it's in: up to the next section, or 8 bars.
        menu.addAction("Add Section Here", this, [this, data, time](){
            SongSection added;
            added.start = snapped(time, true, Qt::NoModifier);
            added.end = added.start + 8 * std::max(1, data->beats().beatsPerBar()) * 60.0 / std::max(1.0, data->bpm() > 0 ? data->bpm() : 120.0);
            for(const SongSection &other : data->sections())
                if(other.start > added.start)
                {
                    added.end = std::min(added.end, other.start);
                    break;
                }
            for(const SongSection &other : data->sections())
                if(other.end > added.start - 0.01 && other.start < added.start)
                    added.start = other.end;
            added.type = "verse";
            if(added.end > added.start + 0.1)
            {
                data->sections().append(added);
                data->sortNotation();
                notationEdited();
            }
        });
    }
    menu.addSeparator();
    QAction *stems = menu.addAction("Show Stems", this, [this](bool t_checked){
        m_impl->showStemChanges = t_checked;
        update();
        emit contentChanged();
    });
    stems->setCheckable(true);
    stems->setChecked(m_impl->showStemChanges);

    menu.exec(t_event->globalPos());
}


} // namespace photon
