#include <algorithm>
#include <cmath>
#include <QRegularExpression>
#include "pixellayoutedit.h"
#include "pixel/pixelsourcelayout.h"
#include "pixel/pixelsource.h"
#include "pixel/fixturepixelsource.h"
#include "fixture/fixture.h"
#include "scene/sceneobject.h"

namespace photon {
namespace PixelLayoutEdit {

QString sourceName(const PixelSourceLayout *t_layout)
{
    if(!t_layout || !t_layout->source())
        return QStringLiteral("Unnamed");
    PixelSource *source = t_layout->source();
    if(auto *fixtureSource = dynamic_cast<FixturePixelSource*>(source))
        return fixtureSource->fixture() ? fixtureSource->fixture()->name() : QStringLiteral("Fixture");
    if(auto *object = dynamic_cast<SceneObject*>(source))
        return object->name();
    return QStringLiteral("Unnamed");
}

QVector<PixelRef> sourcePixels(PixelSourceLayout *t_layout)
{
    QVector<PixelRef> result;
    if(!t_layout)
        return result;
    const int count = t_layout->pixelCount();
    result.reserve(count);
    for(int i = 0; i < count; ++i)
        result.append({t_layout, i});
    return result;
}

QVector<PixelRef> allPixels(const PixelLayout *t_layout)
{
    QVector<PixelRef> result;
    for(auto *sourceLayout : t_layout->sourceLayouts())
        result += sourcePixels(sourceLayout);
    return result;
}

QVector<PixelRef> groupPixels(const PixelLayout *t_layout, const PixelLayoutGroup &t_group)
{
    QVector<PixelRef> result;
    for(const auto &run : t_group.runs)
    {
        PixelSourceLayout *sourceLayout = t_layout->sourceLayoutFor(run.sourceId);
        if(!sourceLayout)
            continue;
        const int count = sourceLayout->pixelCount();
        for(int i = run.first, n = 0; n < run.count(); i += run.step(), ++n)
            if(i >= 0 && i < count)
                result.append({sourceLayout, i});
    }
    return result;
}

QVector<PixelRef> runBetween(const PixelRef &t_from, const PixelRef &t_to)
{
    QVector<PixelRef> result;
    if(t_from.layout != t_to.layout || !t_from.layout)
        return result;
    const int step = t_to.index < t_from.index ? -1 : 1;
    for(int i = t_from.index; ; i += step)
    {
        result.append({t_from.layout, i});
        if(i == t_to.index)
            break;
    }
    return result;
}

QVector<PixelLayoutRun> toRuns(const QVector<PixelRef> &t_pixels)
{
    QVector<PixelLayoutRun> runs;
    PixelSourceLayout *runLayout = nullptr;
    for(const auto &pixel : t_pixels)
    {
        if(!pixel.layout || !pixel.layout->source())
            continue;
        if(!runs.isEmpty() && pixel.layout == runLayout)
        {
            PixelLayoutRun &run = runs.last();
            const int step = pixel.index - run.last;
            // A one-pixel run can go either way; a longer one keeps its way.
            if((step == 1 || step == -1) && (run.first == run.last || step == run.step()))
            {
                run.last = pixel.index;
                continue;
            }
        }
        runs.append({pixel.layout->source()->sourceUniqueId(), pixel.index, pixel.index});
        runLayout = pixel.layout;
    }
    return runs;
}

QString describe(const QVector<PixelRef> &t_pixels)
{
    // Runs again here (not toRuns()) to keep the layout pointer for names.
    QStringList items;
    PixelSourceLayout *lastNamed = nullptr;
    int i = 0;
    while(i < t_pixels.size())
    {
        const PixelRef start = t_pixels[i];
        int end = i;
        int step = 0;
        while(end + 1 < t_pixels.size() && t_pixels[end + 1].layout == start.layout)
        {
            const int d = t_pixels[end + 1].index - t_pixels[end].index;
            if((d != 1 && d != -1) || (step != 0 && d != step))
                break;
            step = d;
            ++end;
        }
        QString range = end == i ? QString::number(start.index)
                                 : QString("%1-%2").arg(start.index).arg(t_pixels[end].index);
        if(start.layout != lastNamed)
        {
            range = sourceName(start.layout) + " " + range;
            lastNamed = start.layout;
        }
        items << range;
        i = end + 1;
    }
    return items.join(", ");
}

QVector<PixelRef> parse(const QString &t_text, const PixelLayout *t_layout, bool *t_ok, QString *t_error)
{
    auto fail = [&](const QString &message) {
        if(t_ok)
            *t_ok = false;
        if(t_error)
            *t_error = message;
        return QVector<PixelRef>{};
    };

    // Longest name first, so "Strip 10" wins over "Strip 1".
    QVector<PixelSourceLayout*> sources = t_layout->sourceLayouts();
    std::sort(sources.begin(), sources.end(), [](PixelSourceLayout *a, PixelSourceLayout *b) {
        return sourceName(a).size() > sourceName(b).size();
    });

    static const QRegularExpression rangePattern(QStringLiteral("^(\\d+)(?:\\s*-\\s*(\\d+))?$"));
    QVector<PixelRef> result;
    PixelSourceLayout *current = nullptr;
    for(const QString &rawItem : t_text.split(',', Qt::SkipEmptyParts))
    {
        QString item = rawItem.trimmed();
        if(item.isEmpty())
            continue;
        for(auto *source : sources)
        {
            const QString name = sourceName(source);
            if(item.size() > name.size() && item.startsWith(name, Qt::CaseInsensitive) && item[name.size()].isSpace())
            {
                current = source;
                item = item.mid(name.size()).trimmed();
                break;
            }
        }
        if(!current)
            return fail(QString("\"%1\" doesn't start with a source name").arg(rawItem.trimmed()));
        const auto match = rangePattern.match(item);
        if(!match.hasMatch())
            return fail(QString("\"%1\" isn't a pixel number or range like 0-49").arg(rawItem.trimmed()));
        const int a = match.captured(1).toInt();
        const int b = match.captured(2).isEmpty() ? a : match.captured(2).toInt();
        const int count = current->pixelCount();
        if(a >= count || b >= count)
            return fail(QString("%1 only has pixels 0-%2").arg(sourceName(current)).arg(count - 1));
        result += runBetween({current, a}, {current, b});
    }
    if(t_ok)
        *t_ok = true;
    return result;
}

QVector<QPointF> line(int t_count, QPointF t_start, QPointF t_end)
{
    QVector<QPointF> points;
    points.reserve(qMax(t_count, 0));
    for(int i = 0; i < t_count; ++i)
    {
        const double t = t_count == 1 ? 0.5 : double(i) / (t_count - 1);
        points.append(t_start + (t_end - t_start) * t);
    }
    return points;
}

QVector<QPointF> arc(int t_count, QPointF t_center, double t_radius, double t_startDegrees,
                     double t_sweepDegrees, bool t_closed)
{
    QVector<QPointF> points;
    points.reserve(qMax(t_count, 0));
    const int divisions = t_closed ? t_count : t_count - 1;
    for(int i = 0; i < t_count; ++i)
    {
        const double t = divisions <= 0 ? 0.0 : double(i) / divisions;
        const double radians = (t_startDegrees + t_sweepDegrees * t) * M_PI / 180.0;
        points.append(t_center + QPointF(std::cos(radians), std::sin(radians)) * t_radius);
    }
    return points;
}

QVector<QPointF> grid(int t_count, const QRectF &t_rect, int t_columns, bool t_serpentine,
                      bool t_columnsFirst, bool t_honeycomb)
{
    QVector<QPointF> points;
    if(t_count <= 0)
        return points;
    const int across = qBound(1, t_columns, t_count);           // cells along a line
    const int lines = (t_count + across - 1) / across;          // lines needed
    const int cols = t_columnsFirst ? lines : across;
    const int rows = t_columnsFirst ? across : lines;

    // Honeycomb rows are half a cell longer, so the cell is a little smaller.
    const double colSpan = (t_honeycomb && rows > 1) ? cols - 0.5 : cols - 1;
    const double dx = colSpan > 0 ? t_rect.width() / colSpan : 0.0;
    const double dy = rows > 1 ? t_rect.height() / (rows - 1) : 0.0;
    const double x0 = cols == 1 && !(t_honeycomb && rows > 1) ? t_rect.center().x() : t_rect.left();
    const double y0 = rows == 1 ? t_rect.center().y() : t_rect.top();

    points.reserve(t_count);
    for(int i = 0; i < t_count; ++i)
    {
        const int lineIndex = i / across;
        int along = i % across;
        if(t_serpentine && (lineIndex % 2 == 1))
            along = across - 1 - along;
        const int row = t_columnsFirst ? along : lineIndex;
        const int col = t_columnsFirst ? lineIndex : along;
        const double shift = (t_honeycomb && (row % 2 == 1)) ? 0.5 : 0.0;
        points.append(QPointF(x0 + (col + shift) * dx, y0 + row * dy));
    }
    return points;
}

QVector<QPointF> beeEye(int t_count, QPointF t_center, double t_radius)
{
    QVector<QPointF> points;
    if(t_count <= 0)
        return points;
    int rings = 0;
    while(1 + 3 * rings * (rings + 1) < t_count)
        ++rings;
    const double spacing = rings > 0 ? t_radius / rings : 0.0;

    points.append(t_center);
    // Each ring k is a hexagon with k points per side, corners k*spacing out.
    for(int k = 1; k <= rings && points.size() < t_count; ++k)
    {
        for(int side = 0; side < 6 && points.size() < t_count; ++side)
        {
            const double a0 = (60.0 * side - 90.0) * M_PI / 180.0;
            const double a1 = (60.0 * (side + 1) - 90.0) * M_PI / 180.0;
            const QPointF c0 = QPointF(std::cos(a0), std::sin(a0)) * (k * spacing);
            const QPointF c1 = QPointF(std::cos(a1), std::sin(a1)) * (k * spacing);
            for(int j = 0; j < k && points.size() < t_count; ++j)
                points.append(t_center + c0 + (c1 - c0) * (double(j) / k));
        }
    }
    return points;
}

QVector<QPointF> distribute(const QVector<QPointF> &t_points)
{
    if(t_points.size() < 3)
        return t_points;
    QVector<double> along(t_points.size(), 0.0);
    for(int i = 1; i < t_points.size(); ++i)
    {
        const QPointF d = t_points[i] - t_points[i - 1];
        along[i] = along[i - 1] + std::hypot(d.x(), d.y());
    }
    const double total = along.last();
    if(total <= 0.0)
        return t_points;

    QVector<QPointF> result;
    result.reserve(t_points.size());
    int segment = 1;
    for(int i = 0; i < t_points.size(); ++i)
    {
        const double target = total * i / (t_points.size() - 1);
        while(segment < t_points.size() - 1 && along[segment] < target)
            ++segment;
        const double length = along[segment] - along[segment - 1];
        const double t = length > 0.0 ? (target - along[segment - 1]) / length : 0.0;
        result.append(t_points[segment - 1] + (t_points[segment] - t_points[segment - 1]) * qBound(0.0, t, 1.0));
    }
    return result;
}

QRectF bounds(const QVector<QPointF> &t_points)
{
    if(t_points.isEmpty())
        return QRectF();
    double left = t_points[0].x(), right = left, top = t_points[0].y(), bottom = top;
    for(const auto &p : t_points)
    {
        left = std::min(left, p.x());
        right = std::max(right, p.x());
        top = std::min(top, p.y());
        bottom = std::max(bottom, p.y());
    }
    return QRectF(QPointF(left, top), QPointF(right, bottom));
}

QVector<QPointF> flip(const QVector<QPointF> &t_points, Qt::Orientation t_axis)
{
    const QPointF c = bounds(t_points).center();
    QVector<QPointF> result;
    result.reserve(t_points.size());
    for(const auto &p : t_points)
        result.append(t_axis == Qt::Horizontal ? QPointF(2 * c.x() - p.x(), p.y()) : QPointF(p.x(), 2 * c.y() - p.y()));
    return result;
}

QVector<QPointF> align(const QVector<QPointF> &t_points, Align t_align)
{
    const QRectF b = bounds(t_points);
    QVector<QPointF> result;
    result.reserve(t_points.size());
    for(QPointF p : t_points)
    {
        switch(t_align)
        {
        case AlignLeft:    p.setX(b.left()); break;
        case AlignHCenter: p.setX(b.center().x()); break;
        case AlignRight:   p.setX(b.right()); break;
        case AlignTop:     p.setY(b.top()); break;
        case AlignVCenter: p.setY(b.center().y()); break;
        case AlignBottom:  p.setY(b.bottom()); break;
        }
        result.append(p);
    }
    return result;
}

QVector<QPointF> snap(const QVector<QPointF> &t_points, double t_gridSize)
{
    if(t_gridSize <= 0.0)
        return t_points;
    QVector<QPointF> result;
    result.reserve(t_points.size());
    for(const auto &p : t_points)
        result.append(QPointF(std::round(p.x() / t_gridSize) * t_gridSize, std::round(p.y() / t_gridSize) * t_gridSize));
    return result;
}

} // namespace PixelLayoutEdit
} // namespace photon
