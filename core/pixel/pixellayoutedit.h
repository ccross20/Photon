#ifndef PHOTON_PIXELLAYOUTEDIT_H
#define PHOTON_PIXELLAYOUTEDIT_H

#include <QPointF>
#include <QRectF>
#include <QString>
#include <QVector>
#include <QHash>
#include "photon-global.h"
#include "pixel/pixellayout.h"

namespace photon {

// The pixel layout editor's operations, free of widgets so they can be tested:
// selections of pixels, groups' runs, range text, and the shapes the Arrange
// tools lay a selection out in. Positions are canvas space (0..1, y down).
namespace PixelLayoutEdit {

// One pixel of a layout: its source's layout and its index there.
struct PixelRef
{
    PixelSourceLayout *layout = nullptr;
    int index = 0;
    bool operator==(const PixelRef &o) const { return layout == o.layout && index == o.index; }
    bool operator!=(const PixelRef &o) const { return !(*this == o); }
};
inline size_t qHash(const PixelRef &r, size_t seed = 0) { return ::qHash(quintptr(r.layout), seed) ^ ::qHash(r.index, seed); }

// The name a source shows under in the editor (strip or fixture name).
PHOTONCORE_EXPORT QString sourceName(const PixelSourceLayout *);

// All of a source's pixels, in order.
PHOTONCORE_EXPORT QVector<PixelRef> sourcePixels(PixelSourceLayout *);
// Every pixel of the layout, source by source.
PHOTONCORE_EXPORT QVector<PixelRef> allPixels(const PixelLayout *);
// A group's pixels in its order (runs cut short at their source's end;
// sources not in the layout skipped).
PHOTONCORE_EXPORT QVector<PixelRef> groupPixels(const PixelLayout *, const PixelLayoutGroup &);
// The pixels from t_from to t_to along one source, both included, in that
// direction. Empty if they're on different sources.
PHOTONCORE_EXPORT QVector<PixelRef> runBetween(const PixelRef &t_from, const PixelRef &t_to);

// Pixels as runs: consecutive pixels of one source going the same way merge.
PHOTONCORE_EXPORT QVector<PixelLayoutRun> toRuns(const QVector<PixelRef> &);

// Readable ranges, e.g. "Left 0-99, Right 49-0, Right 60". A source name is
// written once for consecutive runs of it ("Left 0-9, 20-29").
PHOTONCORE_EXPORT QString describe(const QVector<PixelRef> &);
// Reads describe()'s format back. Items are comma separated; each is
// "<source name> <n>" or "<source name> <a>-<b>" (b < a runs backwards), and
// may leave out the name to mean the previous item's source. Names match
// case-insensitively, longest first. On failure *t_error says which item.
PHOTONCORE_EXPORT QVector<PixelRef> parse(const QString &, const PixelLayout *, bool *t_ok = nullptr,
                                          QString *t_error = nullptr);

// ---- Shapes: exactly t_count points, in order ----

// Evenly from t_start to t_end, both included.
PHOTONCORE_EXPORT QVector<QPointF> line(int t_count, QPointF t_start, QPointF t_end);
// Around t_center, starting at t_startDegrees (0 = +x, clockwise on screen)
// and sweeping t_sweepDegrees (negative = anticlockwise). An arc includes
// both ends; a closed circle (t_closed) doesn't repeat its start.
PHOTONCORE_EXPORT QVector<QPointF> arc(int t_count, QPointF t_center, double t_radius, double t_startDegrees,
                                       double t_sweepDegrees, bool t_closed);
// Row by row across t_rect, t_columns wide (rows as many as needed).
// Serpentine reverses every other row, the way LED matrices are usually
// wired; t_columnsFirst fills columns instead of rows. t_honeycomb shifts
// every other row half a cell.
PHOTONCORE_EXPORT QVector<QPointF> grid(int t_count, const QRectF &t_rect, int t_columns, bool t_serpentine,
                                        bool t_columnsFirst, bool t_honeycomb = false);
// Hexagonal rings out from t_center (1, then 6, 12, 18...), the outer ring
// reaching t_radius.
PHOTONCORE_EXPORT QVector<QPointF> beeEye(int t_count, QPointF t_center, double t_radius);

// ---- Edits of existing positions, in selection order ----

// The same points spaced evenly along the path they already make.
PHOTONCORE_EXPORT QVector<QPointF> distribute(const QVector<QPointF> &);
// Mirrored about their bounding box's centre.
PHOTONCORE_EXPORT QVector<QPointF> flip(const QVector<QPointF> &, Qt::Orientation t_axis);
enum Align { AlignLeft, AlignHCenter, AlignRight, AlignTop, AlignVCenter, AlignBottom };
PHOTONCORE_EXPORT QVector<QPointF> align(const QVector<QPointF> &, Align);
PHOTONCORE_EXPORT QVector<QPointF> snap(const QVector<QPointF> &, double t_gridSize);
PHOTONCORE_EXPORT QRectF bounds(const QVector<QPointF> &);

} // namespace PixelLayoutEdit

} // namespace photon

#endif // PHOTON_PIXELLAYOUTEDIT_H
