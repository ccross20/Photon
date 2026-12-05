#ifndef PHOTON_PIXELLAYOUTEDITORWIDGET_H
#define PHOTON_PIXELLAYOUTEDITORWIDGET_H

#include <functional>
#include <QHash>
#include <QPointer>
#include <QWidget>
#include "photon-global.h"
#include "pixel/pixellayout.h"
#include "pixellayoutcanvas.h"

class QUndoStack;
class QListWidget;
class QLineEdit;
class QLabel;
class QGroupBox;
class QActionGroup;
class QMenu;

namespace photon {

class ArrangeInspector;

// The whole pixel layout editor: canvas, tools, the layout's sources and
// groups, the selection as editable ranges, and undo.
class PixelLayoutEditorWidget : public QWidget
{
    Q_OBJECT
public:
    explicit PixelLayoutEditorWidget(PixelLayout *, QWidget *parent = nullptr);
    ~PixelLayoutEditorWidget() override;

    PixelLayout *pixelLayout() const { return m_layout; }

    // Everything undo restores: every pixel's position and the groups.
    struct State
    {
        QHash<QByteArray, QVector<QPointF>> positions;   // by source id
        QVector<PixelLayoutGroup> groups;
        bool operator==(const State &o) const { return positions == o.positions && groups == o.groups; }
    };
    State captureState() const;
    void applyState(const State &);

protected:
    void dragEnterEvent(QDragEnterEvent *) override;
    void dragMoveEvent(QDragMoveEvent *) override;
    void dropEvent(QDropEvent *) override;

private slots:
    void beginEdit();
    void endEdit(const QString &description, int mergeId = -1);
    void refreshSources();
    void refreshGroups();
    void refreshSelectionText();
    void sourceRowsChosen();
    void groupRowsChosen();
    void selectionTextEdited();

private:
    void buildActions();
    void applyToSelection(const QString &name, const std::function<QVector<QPointF>(const QVector<QPointF> &)> &);
    void selectEveryNth();
    void growSelection(bool grow);
    void invertSelection();

    void addSourcesMenu();
    void addSceneObject(SceneObject *);
    bool isAlreadyAdded(SceneObject *) const;
    void removeSelectedSources();

    void newGroupFromSelection();
    void setGroupToSelection();
    void reverseGroups();
    void deleteGroups();
    QVector<QByteArray> selectedGroupIds() const;

    QPointer<PixelLayout> m_layout;
    PixelLayoutCanvas *m_canvas;
    QUndoStack *m_undo;
    State m_editBefore;
    int m_editDepth = 0;

    QListWidget *m_sources;
    QListWidget *m_groups;
    ArrangeInspector *m_inspector;
    QLineEdit *m_selectionEdit;
    QLabel *m_selectionCount;
    QLabel *m_hover;
    QActionGroup *m_toolGroup;
    QMenu *m_selectMenu = nullptr;
    QMenu *m_alignMenu = nullptr;
    QHash<int, QAction*> m_toolActions;
    bool m_syncing = false;
};

} // namespace photon

#endif // PHOTON_PIXELLAYOUTEDITORWIDGET_H
