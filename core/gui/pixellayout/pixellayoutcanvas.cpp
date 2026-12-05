#include <algorithm>
#include <cmath>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>
#include "pixellayoutcanvas.h"
#include "pixel/pixelsourcelayout.h"
#include "pixel/pixelsource.h"
#include "pixel/fixturepixelsource.h"

namespace photon {

using namespace PixelLayoutEdit;

namespace {

constexpr double kHitRadius = 8.0;      // widget px
constexpr double kHandleSize = 7.0;
constexpr double kRotateOffset = 26.0;

const QColor kBackground(30, 30, 32);
const QColor kCanvas(40, 40, 44);
const QColor kGrid(52, 52, 58);
const QColor kSelected(255, 255, 255);
const QColor kAccent(255, 160, 40);

QColor sourceColor(int t_index)
{
    static const int hues[] = {195, 140, 330, 50, 265, 15, 100, 225};
    return QColor::fromHsv(hues[t_index % 8], 170, 235);
}

QString toolName(PixelLayoutCanvas::Tool t_tool)
{
    switch(t_tool)
    {
    case PixelLayoutCanvas::Tool_Line: return "Arrange in Line";
    case PixelLayoutCanvas::Tool_Arc: return "Arrange in Arc";
    case PixelLayoutCanvas::Tool_Circle: return "Arrange in Circle";
    case PixelLayoutCanvas::Tool_Grid: return "Arrange in Grid";
    case PixelLayoutCanvas::Tool_Honeycomb: return "Arrange in Honeycomb";
    case PixelLayoutCanvas::Tool_BeeEye: return "Arrange in Bee Eye";
    default: return "Arrange";
    }
}

double length(QPointF p) { return std::hypot(p.x(), p.y()); }

} // namespace

PixelLayoutCanvas::PixelLayoutCanvas(PixelLayout *t_layout, QWidget *t_parent)
    : QWidget(t_parent), m_layout(t_layout)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(300, 300);
    setAttribute(Qt::WA_AcceptTouchEvents, false);
}

// ---- Selection --------------------------------------------------------------

void PixelLayoutCanvas::setSelection(const QVector<PixelRef> &t_selection)
{
    QVector<PixelRef> unique;
    QSet<PixelRef> seen;
    unique.reserve(t_selection.size());
    for(const auto &r : t_selection)
    {
        if(!seen.contains(r))
        {
            seen.insert(r);
            unique.append(r);
        }
    }
    if(unique == m_selection)
        return;
    m_selection = unique;
    m_selected = seen;
    if(m_tool != Tool_Select)
        initArrangeParams();
    update();
    emit selectionChanged();
}

void PixelLayoutCanvas::sanitizeSelection()
{
    if(!m_layout)
        return;
    const auto &sources = m_layout->sourceLayouts();
    QVector<PixelRef> kept;
    for(const auto &r : m_selection)
        if(sources.contains(r.layout) && r.index < r.layout->pixelCount())
            kept.append(r);
    if(kept.size() != m_selection.size())
        setSelection(kept);
    if(m_anchor.layout && !sources.contains(m_anchor.layout))
        m_anchor = PixelRef{};
    if(m_hover.layout && !sources.contains(m_hover.layout))
        m_hover = PixelRef{};
}

QVector<QPointF> PixelLayoutCanvas::selectionPositions() const
{
    QVector<QPointF> positions;
    positions.reserve(m_selection.size());
    for(const auto &r : m_selection)
        positions.append(r.layout->pixelPosition(r.index));
    return positions;
}

void PixelLayoutCanvas::setSelectionPositions(const QVector<QPointF> &t_positions)
{
    QHash<PixelSourceLayout*, QVector<QPair<int, QPointF>>> bySource;
    for(int i = 0; i < m_selection.size() && i < t_positions.size(); ++i)
        bySource[m_selection[i].layout].append({m_selection[i].index, t_positions[i]});
    for(auto it = bySource.cbegin(); it != bySource.cend(); ++it)
        it.key()->setPixelPositions(it.value());
    update();
}

// ---- Tools ------------------------------------------------------------------

void PixelLayoutCanvas::setTool(Tool t_tool)
{
    if(m_tool == t_tool)
        return;
    m_tool = t_tool;
    m_drag = Drag_None;
    if(m_tool != Tool_Select)
        initArrangeParams();
    setCursor(m_tool == Tool_Select ? Qt::ArrowCursor : Qt::CrossCursor);
    update();
    emit toolChanged(m_tool);
    emit arrangeParamsChanged();
}

void PixelLayoutCanvas::setArrangeParams(const ArrangeParams &t_params)
{
    m_params = t_params;
    m_params.columns = qMax(1, m_params.columns);
    update();
}

// Starts a tool's shape around where the selection already is, so there's a
// preview straight away to adjust.
void PixelLayoutCanvas::initArrangeParams()
{
    const QVector<QPointF> positions = selectionPositions();
    QRectF box = bounds(positions);
    const QPointF center = positions.isEmpty() ? QPointF(0.5, 0.5) : box.center();
    double extent = std::max(box.width(), box.height());
    if(extent < 0.05)
        extent = 0.4;
    // The most a shape centred here can reach before leaving the canvas.
    const double room = std::max(0.05, std::min({center.x(), 1.0 - center.x(), center.y(), 1.0 - center.y()}));
    const double radius = std::min(extent / 2, room);

    const int count = qMax(1, int(m_selection.size()));
    m_params.columns = qMax(1, int(std::lround(std::sqrt(double(count)))));

    switch(m_tool)
    {
    case Tool_Line:
        if(box.width() >= box.height())
        {
            m_params.a = QPointF(center.x() - extent / 2, center.y());
            m_params.b = QPointF(center.x() + extent / 2, center.y());
        }
        else
        {
            m_params.a = QPointF(center.x(), center.y() - extent / 2);
            m_params.b = QPointF(center.x(), center.y() + extent / 2);
        }
        break;
    case Tool_Arc:
        m_params.a = center;
        m_params.b = center + QPointF(-radius, 0);   // from the left, over the top
        break;
    case Tool_Circle:
    case Tool_BeeEye:
        m_params.a = center;
        m_params.b = center + QPointF(0, -radius);   // from the top
        break;
    case Tool_Grid:
    case Tool_Honeycomb:
        // A square: a strip's own box is a thin line, no room for rows.
        m_params.a = center - QPointF(radius, radius);
        m_params.b = center + QPointF(radius, radius);
        break;
    default:
        break;
    }
}

QVector<QPointF> PixelLayoutCanvas::arrangePreview() const
{
    const int n = m_selection.size();
    const QPointF a = m_params.a;
    const QPointF b = m_params.b;
    const double radius = length(b - a);
    const double startDegrees = std::atan2(b.y() - a.y(), b.x() - a.x()) * 180.0 / M_PI;

    QVector<QPointF> points;
    switch(m_tool)
    {
    case Tool_Line:
        points = line(n, a, b);
        break;
    case Tool_Arc:
        points = arc(n, a, radius, startDegrees, m_params.sweep, false);
        break;
    case Tool_Circle:
        points = arc(n, a, radius, startDegrees, m_params.clockwise ? 360.0 : -360.0, true);
        break;
    case Tool_Grid:
    case Tool_Honeycomb:
    {
        // a is the corner pixel 0 starts in: lay out in the normal rect, then
        // mirror towards it.
        const QRectF rect = QRectF(a, b).normalized();
        points = grid(n, rect, m_params.columns, m_params.serpentine, m_params.columnsFirst, m_tool == Tool_Honeycomb);
        for(auto &p : points)
        {
            if(b.x() < a.x())
                p.setX(rect.left() + rect.right() - p.x());
            if(b.y() < a.y())
                p.setY(rect.top() + rect.bottom() - p.y());
        }
        break;
    }
    case Tool_BeeEye:
        points = beeEye(n, a, radius);
        break;
    default:
        return selectionPositions();
    }

    const QRectF limits = PixelSourceLayout::pixelBounds();
    for(auto &p : points)
        p = QPointF(qBound(limits.left(), p.x(), limits.right()), qBound(limits.top(), p.y(), limits.bottom()));
    return points;
}

void PixelLayoutCanvas::applyArrange()
{
    if(m_tool == Tool_Select)
        return;
    if(!m_selection.isEmpty())
    {
        const QString name = toolName(m_tool);
        emit editStarted();
        setSelectionPositions(arrangePreview());
        emit editFinished(name);
    }
    setTool(Tool_Select);
}

void PixelLayoutCanvas::cancelArrange()
{
    setTool(Tool_Select);
}

// ---- View -------------------------------------------------------------------

void PixelLayoutCanvas::fitView()
{
    const double margin = 28.0;
    const double side = std::max(50.0, std::min(width(), height()) - 2 * margin);
    m_zoom = side;
    m_pan = QPointF((width() - side) / 2.0, (height() - side) / 2.0);
    m_fitted = true;
    update();
}

void PixelLayoutCanvas::setShowIndices(bool t_show)
{
    m_showIndices = t_show;
    update();
}

void PixelLayoutCanvas::zoomAbout(QPointF t_widgetPos, double t_factor)
{
    const QPointF anchor = toCanvas(t_widgetPos);
    m_zoom = qBound(50.0, m_zoom * t_factor, 200000.0);
    m_pan = t_widgetPos - anchor * m_zoom;
    update();
}

void PixelLayoutCanvas::resizeEvent(QResizeEvent *)
{
    if(!m_fitted)
        fitView();
}

void PixelLayoutCanvas::wheelEvent(QWheelEvent *t_event)
{
    // Trackpad scroll pans (pinch zooms - see event()); a mouse wheel, or
    // scrolling with Cmd/Ctrl held, zooms about the pointer.
    const bool zoomModifier = t_event->modifiers() & Qt::ControlModifier;
    if(!t_event->pixelDelta().isNull() && !zoomModifier)
    {
        m_pan += QPointF(t_event->pixelDelta());
        update();
    }
    else
    {
        const double steps = t_event->angleDelta().y() != 0 ? t_event->angleDelta().y() : t_event->pixelDelta().y();
        zoomAbout(t_event->position(), std::pow(1.0015, steps));
    }
    t_event->accept();
}

bool PixelLayoutCanvas::event(QEvent *t_event)
{
    if(t_event->type() == QEvent::NativeGesture)
    {
        auto *gesture = static_cast<QNativeGestureEvent*>(t_event);
        if(gesture->gestureType() == Qt::ZoomNativeGesture)
        {
            zoomAbout(gesture->position(), 1.0 + gesture->value());
            return true;
        }
    }
    return QWidget::event(t_event);
}

// ---- Hit testing --------------------------------------------------------------

PixelLayoutCanvas::PixelRef PixelLayoutCanvas::pixelAt(QPointF t_widgetPos) const
{
    PixelRef best;
    if(!m_layout)
        return best;
    double bestDistance = kHitRadius;
    for(auto *sourceLayout : m_layout->sourceLayouts())
    {
        const auto &positions = sourceLayout->pixelPositions();
        for(int i = 0; i < positions.size(); ++i)
        {
            const double d = length(toWidget(positions[i]) - t_widgetPos);
            // Prefer a selected pixel when two overlap, so a drag picks up
            // the selection rather than the one under it.
            const double bias = m_selected.contains({sourceLayout, i}) ? 0.5 : 0.0;
            if(d - bias < bestDistance)
            {
                bestDistance = d - bias;
                best = {sourceLayout, i};
            }
        }
    }
    return best;
}

QRectF PixelLayoutCanvas::selectionBox() const
{
    const QRectF b = bounds(selectionPositions());
    return QRectF(toWidget(b.topLeft()), toWidget(b.bottomRight())).adjusted(-8, -8, 8, 8);
}

QVector<QPointF> PixelLayoutCanvas::handlePositions() const
{
    const QRectF r = selectionBox();
    const QPointF c = r.center();
    return {r.topLeft(), QPointF(c.x(), r.top()), r.topRight(), QPointF(r.right(), c.y()),
            r.bottomRight(), QPointF(c.x(), r.bottom()), r.bottomLeft(), QPointF(r.left(), c.y()),
            QPointF(c.x(), r.top() - kRotateOffset)};
}

int PixelLayoutCanvas::handleAt(QPointF t_widgetPos) const
{
    if(m_tool != Tool_Select || m_selection.size() < 2)
        return -1;
    const auto handles = handlePositions();
    for(int i = handles.size() - 1; i >= 0; --i)
        if(length(handles[i] - t_widgetPos) <= kHandleSize + 2)
            return i;
    return -1;
}

// ---- Mouse --------------------------------------------------------------------

void PixelLayoutCanvas::mousePressEvent(QMouseEvent *t_event)
{
    setFocus();
    const QPointF pos = t_event->position();
    m_pressWidget = pos;
    m_lastWidget = pos;

    if(t_event->button() == Qt::MiddleButton || (t_event->button() == Qt::LeftButton && m_spaceDown))
    {
        m_drag = Drag_Pan;
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    if(t_event->button() != Qt::LeftButton || !m_layout)
        return;

    const Qt::KeyboardModifiers mods = t_event->modifiers();

    if(m_tool != Tool_Select)
    {
        if(length(toWidget(m_params.a) - pos) <= kHitRadius + 2)
            m_drag = Drag_ParamA;
        else if(length(toWidget(m_params.b) - pos) <= kHitRadius + 2)
            m_drag = Drag_ParamB;
        else
        {
            // Drag out a new shape from here.
            m_drag = Drag_ParamNew;
            m_dragBox = QRectF(m_params.a, m_params.b);   // to restore on a click
            m_params.a = m_params.b = toCanvas(pos);
        }
        update();
        return;
    }

    const int handle = handleAt(pos);
    if(handle >= 0)
    {
        m_handle = handle;
        beginTransform(handle == 8 ? Drag_Rotate : Drag_Scale);
        return;
    }

    const PixelRef hit = pixelAt(pos);
    if(hit.layout)
    {
        // Alt-click picks the one pixel whatever the mode.
        const bool single = mods & Qt::AltModifier;
        const QVector<PixelRef> unit = single ? QVector<PixelRef>{hit} : expandToMode({hit});
        if(mods & Qt::ShiftModifier)
        {
            QVector<PixelRef> next = m_selection;
            if(m_selectMode == Select_Pixel || single)
            {
                // A run along the strip from the last clicked pixel.
                const auto run = runBetween(m_anchor, hit);
                next += run.isEmpty() ? QVector<PixelRef>{hit} : run;
            }
            else
                next += unit;
            setSelection(next);
            m_anchor = hit;
            return;
        }
        if(mods & Qt::ControlModifier)
        {
            QVector<PixelRef> next = m_selection;
            const bool allSelected = std::all_of(unit.begin(), unit.end(), [this](const PixelRef &r) { return m_selected.contains(r); });
            for(const auto &r : unit)
            {
                if(allSelected)
                    next.removeAll(r);
                else if(!m_selected.contains(r))
                    next.append(r);
            }
            setSelection(next);
            m_anchor = hit;
            return;
        }
        if(single ? m_selection != unit : !m_selected.contains(hit))
            setSelection(unit);
        m_anchor = hit;
        beginTransform(Drag_Move);
        return;
    }

    if(m_selection.size() >= 2 && selectionBox().contains(pos) && !(mods & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier)))
    {
        beginTransform(Drag_Move);
        return;
    }

    m_drag = Drag_Rubber;
    m_rubber = QRectF(pos, pos);
    m_rubberModifiers = mods;
    m_rubberBase = (mods & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier)) ? m_selection : QVector<PixelRef>{};
    if(m_rubberBase.isEmpty())
        setSelection({});
}

QVector<PixelLayoutCanvas::PixelRef> PixelLayoutCanvas::expandToMode(const QVector<PixelRef> &t_pixels) const
{
    if(m_selectMode == Select_Pixel || t_pixels.isEmpty() || !m_layout)
        return t_pixels;

    QVector<PixelRef> out;
    QSet<PixelSourceLayout*> sourcesTaken;
    auto takeSource = [&](PixelSourceLayout *source) {
        if(sourcesTaken.contains(source))
            return;
        sourcesTaken.insert(source);
        out += sourcePixels(source);
    };

    if(m_selectMode == Select_Source)
    {
        for(const auto &r : t_pixels)
            takeSource(r.layout);
        return out;
    }

    // Group: each pixel's first group, in the groups' own order.
    const auto groups = m_layout->groups();
    QVector<QVector<PixelRef>> groupMembers;
    QHash<PixelRef, int> groupOf;
    groupMembers.reserve(groups.size());
    for(const auto &group : groups)
        groupMembers.append(groupPixels(m_layout, group));
    for(int i = groups.size() - 1; i >= 0; --i)   // backwards, so the first group wins
        for(const auto &r : groupMembers[i])
            groupOf.insert(r, i);

    QSet<int> groupsTaken;
    for(const auto &r : t_pixels)
    {
        const int g = groupOf.value(r, -1);
        if(g < 0)
            takeSource(r.layout);
        else if(!groupsTaken.contains(g))
        {
            groupsTaken.insert(g);
            out += groupMembers[g];
        }
    }
    return out;
}

void PixelLayoutCanvas::beginTransform(Drag t_drag)
{
    m_drag = t_drag;
    m_dragOrigin = selectionPositions();
    m_dragBox = bounds(m_dragOrigin);
    emit editStarted();
}

void PixelLayoutCanvas::updateTransform(QPointF t_widgetPos, Qt::KeyboardModifiers t_mods)
{
    const QPointF cur = toCanvas(t_widgetPos);
    const QPointF press = toCanvas(m_pressWidget);
    QVector<QPointF> next = m_dragOrigin;

    if(m_drag == Drag_Move)
    {
        QPointF delta = cur - press;
        if(t_mods & Qt::ShiftModifier)   // keep to one axis
            (std::abs(delta.x()) >= std::abs(delta.y())) ? delta.setY(0) : delta.setX(0);
        for(auto &p : next)
            p += delta;
    }
    else if(m_drag == Drag_Scale)
    {
        // Scale away from the opposite handle (or the centre, with Alt).
        const QRectF b = m_dragBox;
        const QPointF corners[8] = {b.topLeft(), QPointF(b.center().x(), b.top()), b.topRight(), QPointF(b.right(), b.center().y()),
                                    b.bottomRight(), QPointF(b.center().x(), b.bottom()), b.bottomLeft(), QPointF(b.left(), b.center().y())};
        const QPointF start = corners[m_handle];
        const QPointF anchor = (t_mods & Qt::AltModifier) ? b.center() : corners[(m_handle + 4) % 8];
        const bool scalesX = m_handle != 1 && m_handle != 5;
        const bool scalesY = m_handle != 3 && m_handle != 7;
        auto factor = [](double cur, double start, double anchor) {
            const double span = start - anchor;
            return std::abs(span) < 1e-9 ? 1.0 : (cur - anchor) / span;
        };
        double sx = scalesX ? factor(cur.x(), start.x(), anchor.x()) : 1.0;
        double sy = scalesY ? factor(cur.y(), start.y(), anchor.y()) : 1.0;
        if(t_mods & Qt::ShiftModifier)
        {
            const double s = (scalesX && scalesY) ? (std::abs(sx) > std::abs(sy) ? sx : sy) : (scalesX ? sx : sy);
            sx = sy = s;
        }
        for(auto &p : next)
            p = QPointF(anchor.x() + (p.x() - anchor.x()) * sx, anchor.y() + (p.y() - anchor.y()) * sy);
    }
    else if(m_drag == Drag_Rotate)
    {
        const QPointF c = m_dragBox.center();
        double degrees = (std::atan2(cur.y() - c.y(), cur.x() - c.x()) - std::atan2(press.y() - c.y(), press.x() - c.x())) * 180.0 / M_PI;
        if(t_mods & Qt::ShiftModifier)
            degrees = std::round(degrees / 15.0) * 15.0;
        QTransform t;
        t.translate(c.x(), c.y());
        t.rotate(degrees);
        t.translate(-c.x(), -c.y());
        for(auto &p : next)
            p = t.map(p);
    }
    setSelectionPositions(next);
}

void PixelLayoutCanvas::mouseMoveEvent(QMouseEvent *t_event)
{
    const QPointF pos = t_event->position();
    const QPointF last = m_lastWidget;
    m_lastWidget = pos;

    switch(m_drag)
    {
    case Drag_Pan:
        m_pan += pos - last;
        update();
        return;
    case Drag_Move:
    case Drag_Scale:
    case Drag_Rotate:
        updateTransform(pos, t_event->modifiers());
        return;
    case Drag_Rubber:
    {
        m_rubber = QRectF(m_pressWidget, pos).normalized();
        QVector<PixelRef> inside;
        for(const auto &r : allPixels(m_layout))
            if(m_rubber.contains(toWidget(r.layout->pixelPosition(r.index))))
                inside.append(r);
        inside = expandToMode(inside);
        QVector<PixelRef> next = m_rubberBase;
        if(m_rubberModifiers & Qt::AltModifier)
        {
            for(const auto &r : inside)
                next.removeAll(r);
        }
        else if(m_rubberModifiers & Qt::ControlModifier)
        {
            for(const auto &r : inside)
            {
                if(m_rubberBase.contains(r))
                    next.removeAll(r);
                else
                    next.append(r);
            }
        }
        else
            next += inside;
        setSelection(next);
        update();
        return;
    }
    case Drag_ParamA:
        m_params.a = toCanvas(pos);
        emit arrangeParamsChanged();
        update();
        return;
    case Drag_ParamB:
    case Drag_ParamNew:
        m_params.b = toCanvas(pos);
        emit arrangeParamsChanged();
        update();
        return;
    default:
        break;
    }

    const PixelRef hover = m_layout ? pixelAt(pos) : PixelRef{};
    if(hover != m_hover)
    {
        m_hover = hover;
        emit hoverTextChanged(hoverText(hover));
        update();
    }
    if(m_tool == Tool_Select && !m_spaceDown)
    {
        const int handle = handleAt(pos);
        if(handle == 8)
            setCursor(Qt::CrossCursor);
        else if(handle == 0 || handle == 4)
            setCursor(Qt::SizeFDiagCursor);
        else if(handle == 2 || handle == 6)
            setCursor(Qt::SizeBDiagCursor);
        else if(handle == 1 || handle == 5)
            setCursor(Qt::SizeVerCursor);
        else if(handle == 3 || handle == 7)
            setCursor(Qt::SizeHorCursor);
        else
            setCursor(Qt::ArrowCursor);
    }
}

void PixelLayoutCanvas::mouseReleaseEvent(QMouseEvent *t_event)
{
    const Drag drag = m_drag;
    m_drag = Drag_None;
    switch(drag)
    {
    case Drag_Pan:
        setCursor(m_spaceDown ? Qt::OpenHandCursor : (m_tool == Tool_Select ? Qt::ArrowCursor : Qt::CrossCursor));
        break;
    case Drag_Move:
        emit editFinished("Move Pixels");
        break;
    case Drag_Scale:
        emit editFinished("Scale Pixels");
        break;
    case Drag_Rotate:
        emit editFinished("Rotate Pixels");
        break;
    case Drag_Rubber:
        m_rubber = QRectF();
        update();
        break;
    case Drag_ParamNew:
        // A click rather than a drag keeps the shape there was.
        if(length(t_event->position() - m_pressWidget) < 4)
        {
            m_params.a = m_dragBox.topLeft();
            m_params.b = m_dragBox.bottomRight();
            emit arrangeParamsChanged();
            update();
        }
        break;
    default:
        break;
    }
}

void PixelLayoutCanvas::leaveEvent(QEvent *)
{
    if(m_hover.layout)
    {
        m_hover = PixelRef{};
        emit hoverTextChanged(QString());
        update();
    }
}

// ---- Keys ---------------------------------------------------------------------

void PixelLayoutCanvas::nudge(QPointF t_delta)
{
    if(m_selection.isEmpty())
        return;
    QVector<QPointF> next = selectionPositions();
    for(auto &p : next)
        p += t_delta;
    emit editStarted();
    setSelectionPositions(next);
    emit editFinished("Nudge Pixels", 1);   // consecutive nudges undo together
}

void PixelLayoutCanvas::keyPressEvent(QKeyEvent *t_event)
{
    // A nudge is one screen pixel, ten with Shift.
    const double step = (t_event->modifiers() & Qt::ShiftModifier ? 10.0 : 1.0) / m_zoom;
    switch(t_event->key())
    {
    case Qt::Key_Space:
        if(!t_event->isAutoRepeat())
        {
            m_spaceDown = true;
            setCursor(Qt::OpenHandCursor);
        }
        return;
    case Qt::Key_Left:  nudge(QPointF(-step, 0)); return;
    case Qt::Key_Right: nudge(QPointF(step, 0)); return;
    case Qt::Key_Up:    nudge(QPointF(0, -step)); return;
    case Qt::Key_Down:  nudge(QPointF(0, step)); return;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        applyArrange();
        return;
    case Qt::Key_Escape:
        if(m_tool != Tool_Select)
            cancelArrange();
        else
            setSelection({});
        return;
    default:
        QWidget::keyPressEvent(t_event);
    }
}

void PixelLayoutCanvas::keyReleaseEvent(QKeyEvent *t_event)
{
    if(t_event->key() == Qt::Key_Space && !t_event->isAutoRepeat())
    {
        m_spaceDown = false;
        if(m_drag != Drag_Pan)
            setCursor(m_tool == Tool_Select ? Qt::ArrowCursor : Qt::CrossCursor);
        return;
    }
    QWidget::keyReleaseEvent(t_event);
}

// ---- Painting -------------------------------------------------------------------

QString PixelLayoutCanvas::hoverText(const PixelRef &t_ref) const
{
    if(!t_ref.layout)
        return QString();
    QString text = QString("%1, pixel %2").arg(sourceName(t_ref.layout)).arg(t_ref.index);
    PixelSource *source = t_ref.layout->source();
    if(source && !dynamic_cast<FixturePixelSource*>(source))
    {
        int universe = 0;
        int channel = 0;
        source->pixelAddress(t_ref.index, &universe, &channel);
        text += QString(" - universe %1, channel %2").arg(universe).arg(channel + 1);
    }
    const QPointF p = t_ref.layout->pixelPosition(t_ref.index);
    text += QString(" - (%1, %2)").arg(p.x(), 0, 'f', 3).arg(p.y(), 0, 'f', 3);
    return text;
}

void PixelLayoutCanvas::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(rect(), kBackground);
    if(!m_layout)
        return;

    // The canvas square, with a grid every 0.1 (and 0.01 once zoomed in).
    const QRectF square(toWidget(QPointF(0, 0)), toWidget(QPointF(1, 1)));
    painter.fillRect(square, kCanvas);
    auto drawGrid = [&](double spacing, const QColor &color) {
        painter.setPen(QPen(color, 1));
        for(double v = spacing; v < 1.0 - 1e-9; v += spacing)
        {
            painter.drawLine(toWidget(QPointF(v, 0)), toWidget(QPointF(v, 1)));
            painter.drawLine(toWidget(QPointF(0, v)), toWidget(QPointF(1, v)));
        }
    };
    if(m_zoom * 0.01 > 12)
        drawGrid(0.01, kGrid.darker(115));
    drawGrid(0.1, kGrid);
    painter.setPen(QPen(kGrid.lighter(150), 1));
    painter.drawRect(square);

    drawSources(painter);
    if(m_tool == Tool_Select)
        drawSelection(painter);
    else
        drawArrangePreview(painter);

    if(!m_rubber.isNull())
    {
        painter.setPen(QPen(kSelected, 1, Qt::DashLine));
        painter.setBrush(QColor(255, 255, 255, 25));
        painter.drawRect(m_rubber);
    }
}

void PixelLayoutCanvas::drawSources(QPainter &t_painter)
{
    const double radius = qBound(2.0, m_zoom * 0.0035, 6.0);
    const auto &sources = m_layout->sourceLayouts();
    const QRectF visible = QRectF(rect()).adjusted(-20, -20, 20, 20);
    QSet<qint64> labelCells;   // where pixel numbers are already drawn

    for(int s = 0; s < sources.size(); ++s)
    {
        PixelSourceLayout *sourceLayout = sources[s];
        const auto &positions = sourceLayout->pixelPositions();
        if(positions.isEmpty())
            continue;
        const QColor color = sourceColor(s);

        // The strip's path, so its order reads at a glance.
        QPolygonF path;
        path.reserve(positions.size());
        for(const auto &p : positions)
            path << toWidget(p);
        QColor pathColor = color;
        pathColor.setAlpha(90);
        t_painter.setPen(QPen(pathColor, 1.2));
        t_painter.setBrush(Qt::NoBrush);
        t_painter.drawPolyline(path);

        // Arrowheads along it, about every 90 screen pixels, pointing on.
        double run = 0.0;
        for(int i = 1; i < path.size(); ++i)
        {
            const QPointF d = path[i] - path[i - 1];
            const double len = length(d);
            run += len;
            if(run < 90.0 || len < 6.0)
                continue;
            run = 0.0;
            const QPointF mid = (path[i] + path[i - 1]) / 2.0;
            const QPointF dir = d / len;
            const QPointF normal(-dir.y(), dir.x());
            QPolygonF arrow;
            arrow << mid + dir * 5 << mid - dir * 4 + normal * 4 << mid - dir * 4 - normal * 4;
            t_painter.setPen(Qt::NoPen);
            t_painter.setBrush(pathColor);
            t_painter.drawPolygon(arrow);
        }

        // The pixels.
        t_painter.setPen(Qt::NoPen);
        t_painter.setBrush(color);
        for(int i = 0; i < path.size(); ++i)
        {
            if(visible.contains(path[i]) && !m_selected.contains({sourceLayout, i}))
                t_painter.drawEllipse(path[i], radius, radius);
        }

        // Pixel 0: a ring and the source's name.
        t_painter.setPen(QPen(color, 1.5));
        t_painter.setBrush(Qt::NoBrush);
        t_painter.drawEllipse(path[0], radius + 3.5, radius + 3.5);
        t_painter.setPen(color.lighter(120));
        t_painter.drawText(path[0] + QPointF(radius + 7, -radius - 4), sourceName(sourceLayout));

        // Pixel numbers: always if asked for, else once pixels are well
        // apart. Labelled at a round step (every 1, 2, 5, 10, 20...) that
        // leaves room between them, plus the last pixel.
        if(path.size() > 1)
        {
            QVector<double> gaps;
            const int stride = std::max(1, int(path.size()) / 200);
            for(int i = stride; i < path.size(); i += stride)
                gaps.append(length(path[i] - path[i - stride]) / stride);
            std::nth_element(gaps.begin(), gaps.begin() + gaps.size() / 2, gaps.end());
            const double gap = std::max(gaps[gaps.size() / 2], 0.01);

            if(m_showIndices || gap > 28)
            {
                static const int steps[] = {1, 2, 5, 10, 20, 50, 100, 200, 500, 1000, 2000, 5000};
                int step = 10000;
                for(int candidate : steps)
                {
                    if(candidate * gap >= 30)
                    {
                        step = candidate;
                        break;
                    }
                }
                QFont font = t_painter.font();
                font.setPointSizeF(font.pointSizeF() * 0.85);
                t_painter.setFont(font);
                t_painter.setPen(QColor(225, 225, 225));
                for(int i = 0; i < path.size(); ++i)
                {
                    if((i % step != 0 && i != path.size() - 1) || !visible.contains(path[i]))
                        continue;
                    // Skip a number that would land on one already drawn
                    // (another strip's, or the last pixel's next to a step).
                    const QPointF at = path[i] + QPointF(radius + 2, radius + 11);
                    const qint64 cell = (qint64(std::floor(at.x() / 24)) << 32) ^ qint64(std::floor(at.y() / 12));
                    if(labelCells.contains(cell))
                        continue;
                    labelCells.insert(cell);
                    t_painter.drawText(at, QString::number(i));
                }
                t_painter.setFont(QFont());
            }
        }
    }

    // Selected pixels on top.
    t_painter.setPen(QPen(QColor(0, 0, 0, 160), 1));
    t_painter.setBrush(kSelected);
    for(const auto &r : m_selection)
    {
        const QPointF p = toWidget(r.layout->pixelPosition(r.index));
        if(visible.contains(p))
            t_painter.drawEllipse(p, radius + 1, radius + 1);
    }

    if(m_hover.layout && m_hover.index < m_hover.layout->pixelCount())
    {
        t_painter.setPen(QPen(kAccent, 2));
        t_painter.setBrush(Qt::NoBrush);
        t_painter.drawEllipse(toWidget(m_hover.layout->pixelPosition(m_hover.index)), radius + 4, radius + 4);
    }
}

void PixelLayoutCanvas::drawSelection(QPainter &t_painter)
{
    if(m_selection.size() < 2 || m_drag == Drag_Rubber)
        return;
    const QRectF box = selectionBox();
    t_painter.setPen(QPen(QColor(255, 255, 255, 140), 1, Qt::DashLine));
    t_painter.setBrush(Qt::NoBrush);
    t_painter.drawRect(box);

    const auto handles = handlePositions();
    t_painter.setPen(QPen(QColor(255, 255, 255, 140), 1));
    t_painter.drawLine(QPointF(box.center().x(), box.top()), handles[8]);
    t_painter.setPen(QPen(Qt::black, 1));
    t_painter.setBrush(Qt::white);
    for(int i = 0; i < 8; ++i)
        t_painter.drawRect(QRectF(handles[i] - QPointF(kHandleSize / 2, kHandleSize / 2), QSizeF(kHandleSize, kHandleSize)));
    t_painter.drawEllipse(handles[8], kHandleSize / 2 + 1, kHandleSize / 2 + 1);
}

void PixelLayoutCanvas::drawArrangePreview(QPainter &t_painter)
{
    const QPointF a = toWidget(m_params.a);
    const QPointF b = toWidget(m_params.b);

    // The shape's guide.
    t_painter.setPen(QPen(QColor(kAccent.red(), kAccent.green(), kAccent.blue(), 120), 1, Qt::DashLine));
    t_painter.setBrush(Qt::NoBrush);
    const double r = length(b - a);
    switch(m_tool)
    {
    case Tool_Arc:
    case Tool_Circle:
    case Tool_BeeEye:
        t_painter.drawEllipse(a, r, r);
        t_painter.drawLine(a, b);
        break;
    case Tool_Grid:
    case Tool_Honeycomb:
        t_painter.drawRect(QRectF(a, b).normalized());
        break;
    default:
        t_painter.drawLine(a, b);
        break;
    }

    if(m_selection.isEmpty())
    {
        t_painter.setPen(QColor(220, 220, 220));
        t_painter.drawText(rect().adjusted(12, 12, -12, -12), Qt::AlignTop | Qt::AlignHCenter,
                           "Select pixels to arrange, then drag out the shape");
    }
    else
    {
        const QVector<QPointF> preview = arrangePreview();
        QPolygonF path;
        for(const auto &p : preview)
            path << toWidget(p);
        t_painter.setPen(QPen(kAccent, 1.2));
        t_painter.drawPolyline(path);
        const double radius = qBound(2.0, m_zoom * 0.0035, 6.0);
        t_painter.setPen(Qt::NoPen);
        t_painter.setBrush(kAccent);
        for(const auto &p : path)
            t_painter.drawEllipse(p, radius, radius);
        if(!path.isEmpty())
        {
            t_painter.setPen(QPen(kAccent, 1.5));
            t_painter.setBrush(Qt::NoBrush);
            t_painter.drawEllipse(path[0], radius + 3.5, radius + 3.5);
        }
    }

    // The two points it's dragged out with.
    t_painter.setPen(QPen(Qt::black, 1));
    t_painter.setBrush(kAccent);
    t_painter.drawRect(QRectF(a - QPointF(5, 5), QSizeF(10, 10)));
    t_painter.setBrush(Qt::white);
    t_painter.drawRect(QRectF(b - QPointF(5, 5), QSizeF(10, 10)));
}

} // namespace photon
