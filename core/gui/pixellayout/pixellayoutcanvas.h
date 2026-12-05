#ifndef PHOTON_PIXELLAYOUTCANVAS_H
#define PHOTON_PIXELLAYOUTCANVAS_H

#include <QPointer>
#include <QSet>
#include <QWidget>
#include "photon-global.h"
#include "pixel/pixellayout.h"
#include "pixel/pixellayoutedit.h"

namespace photon {

// The pixel layout editor's canvas: draws every source's pixels (each strip
// as a line through its pixels, marked where pixel 0 is), and is where pixels
// are selected, moved/scaled/rotated with a transform box, and laid out by
// the Arrange tools, which preview live until applied.
//
// Edits are written to the layout as they happen (the lights follow a drag);
// editStarted/editFinished bracket each one so the editor can record undo.
class PixelLayoutCanvas : public QWidget
{
    Q_OBJECT
public:
    using PixelRef = PixelLayoutEdit::PixelRef;

    // What a click (or rubber band) on a pixel picks: its whole source, the
    // group it's in (its source when it's in none), or just that pixel.
    enum SelectMode { Select_Source, Select_Group, Select_Pixel };

    enum Tool { Tool_Select, Tool_Line, Tool_Arc, Tool_Circle, Tool_Grid, Tool_Honeycomb, Tool_BeeEye };

    // An Arrange tool's shape. a and b are the two points it's dragged out
    // with: Line start/end, Arc/Circle/Bee Eye centre and a point on the
    // edge, Grid/Honeycomb the corner pixel 0 starts at and the opposite one.
    struct ArrangeParams
    {
        QPointF a;
        QPointF b;
        double sweep = 180.0;       // Arc
        bool clockwise = true;      // Circle
        int columns = 10;           // Grid/Honeycomb: pixels along a row (or column)
        bool serpentine = true;
        bool columnsFirst = false;
    };

    explicit PixelLayoutCanvas(PixelLayout *, QWidget *parent = nullptr);

    // In order - the order Arrange tools lay pixels out in. Selecting a
    // group or strip gives its own order; clicks and Shift-click runs append.
    const QVector<PixelRef> &selection() const { return m_selection; }
    void setSelection(const QVector<PixelRef> &);
    bool isSelected(const PixelRef &r) const { return m_selected.contains(r); }
    // Positions of the selection, in its order.
    QVector<QPointF> selectionPositions() const;
    // Writes positions for the selection (index-parallel to it).
    void setSelectionPositions(const QVector<QPointF> &);

    SelectMode selectMode() const { return m_selectMode; }
    void setSelectMode(SelectMode t_mode) { m_selectMode = t_mode; }

    Tool tool() const { return m_tool; }
    void setTool(Tool);
    ArrangeParams arrangeParams() const { return m_params; }
    void setArrangeParams(const ArrangeParams &);
    // Where the selection would go with the current tool and params.
    QVector<QPointF> arrangePreview() const;
    void applyArrange();
    void cancelArrange();

    void fitView();
    void setShowIndices(bool);
    // Drops selected pixels that no longer exist (a strip got shorter or a
    // source was removed).
    void sanitizeSelection();

signals:
    void selectionChanged();
    void toolChanged(photon::PixelLayoutCanvas::Tool);
    void arrangeParamsChanged();
    void hoverTextChanged(const QString &);
    void editStarted();
    void editFinished(const QString &description, int mergeId = -1);

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void keyReleaseEvent(QKeyEvent *) override;
    void leaveEvent(QEvent *) override;
    bool event(QEvent *) override;

private:
    enum Drag { Drag_None, Drag_Pan, Drag_Rubber, Drag_Move, Drag_Scale, Drag_Rotate, Drag_ParamA, Drag_ParamB, Drag_ParamNew };

    QPointF toWidget(QPointF canvas) const { return m_pan + canvas * m_zoom; }
    QPointF toCanvas(QPointF widget) const { return (widget - m_pan) / m_zoom; }
    void zoomAbout(QPointF widgetPos, double factor);

    PixelRef pixelAt(QPointF widgetPos) const;
    // The pixels a click on these picks in the current select mode.
    QVector<PixelRef> expandToMode(const QVector<PixelRef> &) const;
    QRectF selectionBox() const;                 // widget space
    QVector<QPointF> handlePositions() const;    // 8 scale handles, then rotate
    int handleAt(QPointF widgetPos) const;       // -1 none, 0-7 scale, 8 rotate

    void initArrangeParams();
    void beginTransform(Drag);
    void updateTransform(QPointF widgetPos, Qt::KeyboardModifiers);
    void nudge(QPointF delta);

    void drawSources(QPainter &);
    void drawSelection(QPainter &);
    void drawArrangePreview(QPainter &);
    QString hoverText(const PixelRef &) const;

    QPointer<PixelLayout> m_layout;
    QVector<PixelRef> m_selection;
    QSet<PixelRef> m_selected;
    PixelRef m_anchor;                           // last clicked, for Shift-click runs

    SelectMode m_selectMode = Select_Source;
    Tool m_tool = Tool_Select;
    ArrangeParams m_params;

    double m_zoom = 400.0;                       // widget pixels per canvas unit
    QPointF m_pan;                               // widget position of canvas (0,0)
    bool m_fitted = false;
    bool m_showIndices = false;
    bool m_spaceDown = false;

    Drag m_drag = Drag_None;
    int m_handle = -1;
    QPointF m_pressWidget;
    QPointF m_lastWidget;
    QVector<QPointF> m_dragOrigin;               // selection positions at press
    QRectF m_dragBox;                            // selection box (canvas) at press
    QRectF m_rubber;                             // widget space
    Qt::KeyboardModifiers m_rubberModifiers;
    QVector<PixelRef> m_rubberBase;
    PixelRef m_hover;
};

} // namespace photon

Q_DECLARE_METATYPE(photon::PixelLayoutCanvas::Tool)

#endif // PHOTON_PIXELLAYOUTCANVAS_H
