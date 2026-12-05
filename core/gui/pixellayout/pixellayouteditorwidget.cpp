#include <algorithm>
#include <cmath>
#include <QAction>
#include <QActionGroup>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QToolBar>
#include <QWidgetAction>
#include <QToolButton>
#include <QUndoStack>
#include <QUuid>
#include <QVBoxLayout>
#include "pixellayouteditorwidget.h"
#include "pixel/pixelsourcelayout.h"
#include "pixel/pixelsource.h"
#include "pixel/fixturepixelsource.h"
#include "fixture/fixture.h"
#include "fixture/capability/colorcapability.h"
#include "fixture/capability/fixturecapability.h"
#include "scene/sceneobject.h"
#include "scene/sceneiterator.h"
#include "scene/scenemodel.h"
#include "photoncore.h"
#include "project/project.h"

namespace photon {

using namespace PixelLayoutEdit;

namespace {

QColor swatchColor(int t_index)
{
    static const int hues[] = {195, 140, 330, 50, 265, 15, 100, 225};
    return QColor::fromHsv(hues[t_index % 8], 170, 235);
}

QIcon swatch(const QColor &t_color)
{
    QPixmap pixmap(12, 12);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(t_color);
    painter.drawEllipse(QRectF(1, 1, 10, 10));
    return QIcon(pixmap);
}

// One undoable edit: the layout before and after.
class StateCommand : public QUndoCommand
{
public:
    StateCommand(PixelLayoutEditorWidget *t_editor, const PixelLayoutEditorWidget::State &t_before,
                 const PixelLayoutEditorWidget::State &t_after, const QString &t_text, int t_mergeId)
        : m_editor(t_editor), m_before(t_before), m_after(t_after), m_mergeId(t_mergeId)
    {
        setText(t_text);
    }

    // Already applied when pushed - the edit happened live.
    void redo() override
    {
        if(m_first)
            m_first = false;
        else
            m_editor->applyState(m_after);
    }
    void undo() override { m_editor->applyState(m_before); }
    int id() const override { return m_mergeId; }
    bool mergeWith(const QUndoCommand *t_other) override
    {
        m_after = static_cast<const StateCommand*>(t_other)->m_after;
        return true;
    }

private:
    PixelLayoutEditorWidget *m_editor;
    PixelLayoutEditorWidget::State m_before;
    PixelLayoutEditorWidget::State m_after;
    int m_mergeId;
    bool m_first = true;
};

} // namespace

// ---- Arrange tool settings ----------------------------------------------------

// The active Arrange tool's settings, kept in step with dragging its shape on
// the canvas.
class ArrangeInspector : public QGroupBox
{
public:
    ArrangeInspector(PixelLayoutCanvas *t_canvas) : QGroupBox("Arrange"), m_canvas(t_canvas)
    {
        auto *form = new QFormLayout;
        auto spin = [](double min, double max, int decimals, double step) {
            auto *box = new QDoubleSpinBox;
            box->setRange(min, max);
            box->setDecimals(decimals);
            box->setSingleStep(step);
            box->setKeyboardTracking(false);
            return box;
        };
        auto pointRow = [&](QDoubleSpinBox *&x, QDoubleSpinBox *&y) {
            auto *row = new QWidget;
            auto *h = new QHBoxLayout(row);
            h->setContentsMargins(0, 0, 0, 0);
            x = spin(-1, 2, 3, 0.01);
            y = spin(-1, 2, 3, 0.01);
            h->addWidget(x);
            h->addWidget(y);
            return row;
        };

        m_hint = new QLabel;
        m_hint->setWordWrap(true);
        form->addRow(m_hint);
        m_aRow = pointRow(m_ax, m_ay);
        form->addRow("Start", m_aRow);
        m_bRow = pointRow(m_bx, m_by);
        form->addRow("End", m_bRow);
        m_sweep = spin(-360, 360, 1, 5);
        m_sweep->setSuffix(QString::fromUtf8("°"));
        form->addRow("Sweep", m_sweep);
        m_clockwise = new QCheckBox("Clockwise");
        form->addRow(m_clockwise);
        m_columns = new QSpinBox;
        m_columns->setRange(1, 10000);
        m_columns->setKeyboardTracking(false);
        form->addRow("Per row", m_columns);
        m_serpentine = new QCheckBox("Serpentine (every other row reversed)");
        form->addRow(m_serpentine);
        m_columnsFirst = new QCheckBox("Fill columns first");
        form->addRow(m_columnsFirst);

        auto *buttons = new QHBoxLayout;
        auto *apply = new QPushButton("Apply");
        apply->setToolTip("Apply (Return)");
        auto *cancel = new QPushButton("Cancel");
        cancel->setToolTip("Cancel (Esc)");
        buttons->addStretch();
        buttons->addWidget(cancel);
        buttons->addWidget(apply);
        form->addRow(buttons);
        setLayout(form);
        m_form = form;

        connect(apply, &QPushButton::clicked, m_canvas, &PixelLayoutCanvas::applyArrange);
        connect(cancel, &QPushButton::clicked, m_canvas, &PixelLayoutCanvas::cancelArrange);
        for(auto *box : {m_ax, m_ay, m_bx, m_by, m_sweep})
            connect(box, &QDoubleSpinBox::valueChanged, this, [this]() { push(); });
        connect(m_columns, &QSpinBox::valueChanged, this, [this]() { push(); });
        for(auto *check : {m_clockwise, m_serpentine, m_columnsFirst})
            connect(check, &QCheckBox::toggled, this, [this]() { push(); });
        connect(m_canvas, &PixelLayoutCanvas::arrangeParamsChanged, this, [this]() { pull(); });
        connect(m_canvas, &PixelLayoutCanvas::toolChanged, this, [this]() { configure(); });
        configure();
    }

private:
    void configure()
    {
        const auto tool = m_canvas->tool();
        setVisible(tool != PixelLayoutCanvas::Tool_Select);
        const bool round = tool == PixelLayoutCanvas::Tool_Arc || tool == PixelLayoutCanvas::Tool_Circle
                           || tool == PixelLayoutCanvas::Tool_BeeEye;
        const bool grid = tool == PixelLayoutCanvas::Tool_Grid || tool == PixelLayoutCanvas::Tool_Honeycomb;
        static_cast<QLabel*>(m_form->labelForField(m_aRow))->setText(round ? "Centre" : grid ? "Start corner" : "Start");
        static_cast<QLabel*>(m_form->labelForField(m_bRow))->setText(round ? "Edge" : grid ? "Opposite corner" : "End");
        m_form->setRowVisible(m_sweep, tool == PixelLayoutCanvas::Tool_Arc);
        m_form->setRowVisible(m_clockwise, tool == PixelLayoutCanvas::Tool_Circle);
        m_form->setRowVisible(m_columns, grid);
        m_form->setRowVisible(m_serpentine, grid);
        m_form->setRowVisible(m_columnsFirst, grid);

        switch(tool)
        {
        case PixelLayoutCanvas::Tool_Line:
            m_hint->setText("Drag from where the first selected pixel goes to where the last one goes."); break;
        case PixelLayoutCanvas::Tool_Arc:
            m_hint->setText("Drag from the centre out to where the arc starts."); break;
        case PixelLayoutCanvas::Tool_Circle:
            m_hint->setText("Drag from the centre out to where the first pixel goes."); break;
        case PixelLayoutCanvas::Tool_Grid:
        case PixelLayoutCanvas::Tool_Honeycomb:
            m_hint->setText("Drag from the corner the first pixel goes in to the opposite corner."); break;
        case PixelLayoutCanvas::Tool_BeeEye:
            m_hint->setText("Drag from the centre out to the outer ring."); break;
        default:
            break;
        }
        setTitle(QString("Arrange: %1").arg(
            tool == PixelLayoutCanvas::Tool_Line ? "Line" : tool == PixelLayoutCanvas::Tool_Arc ? "Arc"
            : tool == PixelLayoutCanvas::Tool_Circle ? "Circle" : tool == PixelLayoutCanvas::Tool_Grid ? "Grid"
            : tool == PixelLayoutCanvas::Tool_Honeycomb ? "Honeycomb" : "Bee Eye"));
        pull();
    }

    void pull()
    {
        m_syncing = true;
        const auto p = m_canvas->arrangeParams();
        m_ax->setValue(p.a.x()); m_ay->setValue(p.a.y());
        m_bx->setValue(p.b.x()); m_by->setValue(p.b.y());
        m_sweep->setValue(p.sweep);
        m_clockwise->setChecked(p.clockwise);
        m_columns->setValue(p.columns);
        m_serpentine->setChecked(p.serpentine);
        m_columnsFirst->setChecked(p.columnsFirst);
        m_syncing = false;
    }

    void push()
    {
        if(m_syncing)
            return;
        auto p = m_canvas->arrangeParams();
        p.a = QPointF(m_ax->value(), m_ay->value());
        p.b = QPointF(m_bx->value(), m_by->value());
        p.sweep = m_sweep->value();
        p.clockwise = m_clockwise->isChecked();
        p.columns = m_columns->value();
        p.serpentine = m_serpentine->isChecked();
        p.columnsFirst = m_columnsFirst->isChecked();
        m_canvas->setArrangeParams(p);
    }

    PixelLayoutCanvas *m_canvas;
    QFormLayout *m_form;
    QLabel *m_hint;
    QWidget *m_aRow;
    QWidget *m_bRow;
    QDoubleSpinBox *m_ax, *m_ay, *m_bx, *m_by, *m_sweep;
    QCheckBox *m_clockwise, *m_serpentine, *m_columnsFirst;
    QSpinBox *m_columns;
    bool m_syncing = false;
};

// ---- Editor -------------------------------------------------------------------

PixelLayoutEditorWidget::PixelLayoutEditorWidget(PixelLayout *t_layout, QWidget *t_parent)
    : QWidget(t_parent), m_layout(t_layout)
{
    setAcceptDrops(true);
    m_canvas = new PixelLayoutCanvas(t_layout);
    m_undo = new QUndoStack(this);

    // Sidebar: sources, groups, the active tool's settings.
    auto *sourcesBox = new QGroupBox("Sources");
    m_sources = new QListWidget;
    m_sources->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_sources->setToolTip("Click to select a source's pixels. Drop strips or fixtures here to add them.");
    auto *addSource = new QPushButton("Add...");
    auto *removeSource = new QPushButton("Remove");
    auto *sourceButtons = new QHBoxLayout;
    sourceButtons->addWidget(addSource);
    sourceButtons->addWidget(removeSource);
    sourceButtons->addStretch();
    auto *sourcesLayout = new QVBoxLayout(sourcesBox);
    sourcesLayout->addWidget(m_sources);
    sourcesLayout->addLayout(sourceButtons);

    auto *groupsBox = new QGroupBox("Groups");
    m_groups = new QListWidget;
    m_groups->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_groups->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    m_groups->setToolTip("Click to select a group's pixels in its order. Double-click to rename.");
    auto *newGroup = new QPushButton("New");
    newGroup->setToolTip("New group from the selection, in its order");
    auto *setGroup = new QPushButton("Set");
    setGroup->setToolTip("Make the chosen group the selection, in its order");
    auto *reverseGroup = new QPushButton("Reverse");
    reverseGroup->setToolTip("Reverse the chosen groups' order");
    auto *deleteGroup = new QPushButton("Delete");
    auto *groupButtons = new QHBoxLayout;
    for(auto *b : {newGroup, setGroup, reverseGroup, deleteGroup})
        groupButtons->addWidget(b);
    auto *groupsLayout = new QVBoxLayout(groupsBox);
    groupsLayout->addWidget(m_groups);
    groupsLayout->addLayout(groupButtons);

    m_inspector = new ArrangeInspector(m_canvas);

    auto *sidebar = new QWidget;
    auto *sidebarLayout = new QVBoxLayout(sidebar);
    sidebarLayout->setContentsMargins(0, 0, 0, 0);
    sidebarLayout->addWidget(m_inspector);
    sidebarLayout->addWidget(sourcesBox, 1);
    sidebarLayout->addWidget(groupsBox, 1);

    auto *splitter = new QSplitter;
    splitter->addWidget(m_canvas);
    splitter->addWidget(sidebar);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 0);
    splitter->setSizes({900, 320});

    // Selection bar: the selection as editable ranges, and what's under the pointer.
    m_selectionEdit = new QLineEdit;
    m_selectionEdit->setPlaceholderText("Nothing selected - type ranges like \"Left 0-99, Right 49-0\"");
    m_selectionCount = new QLabel;
    m_hover = new QLabel;
    m_hover->setMinimumWidth(320);
    m_hover->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    auto *statusBar = new QHBoxLayout;
    statusBar->addWidget(new QLabel("Selection"));
    statusBar->addWidget(m_selectionEdit, 1);
    statusBar->addWidget(m_selectionCount);
    statusBar->addWidget(m_hover);

    auto *toolbar = new QToolBar;
    toolbar->setToolButtonStyle(Qt::ToolButtonTextOnly);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->addWidget(toolbar);
    layout->addWidget(splitter, 1);
    layout->addLayout(statusBar);

    // Built after the layout so actions can go on the toolbar.
    m_toolGroup = new QActionGroup(this);
    m_toolGroup->setExclusive(true);
    buildActions();
    for(QAction *action : actions())
    {
        if(action->property("toolbar").toBool())
            toolbar->addAction(action);
        else if(action->isSeparator())
            toolbar->addSeparator();
    }
    // Menus on the toolbar.
    auto addMenuButton = [toolbar](const QString &text, QMenu *menu) {
        auto *button = new QToolButton;
        button->setText(text);
        button->setMenu(menu);
        button->setPopupMode(QToolButton::InstantPopup);
        toolbar->addWidget(button);
    };
    addMenuButton("Select", m_selectMenu);
    addMenuButton("Align", m_alignMenu);

    connect(m_canvas, &PixelLayoutCanvas::editStarted, this, &PixelLayoutEditorWidget::beginEdit);
    connect(m_canvas, &PixelLayoutCanvas::editFinished, this, &PixelLayoutEditorWidget::endEdit);
    connect(m_canvas, &PixelLayoutCanvas::selectionChanged, this, &PixelLayoutEditorWidget::refreshSelectionText);
    connect(m_canvas, &PixelLayoutCanvas::selectionChanged, this, [this]() {
        if(m_syncing)
            return;
        // The lists show what was picked from them; a selection made on the
        // canvas isn't one of their rows.
        QSignalBlocker a(m_sources), b(m_groups);
        m_sources->clearSelection();
        m_groups->clearSelection();
    });
    connect(m_canvas, &PixelLayoutCanvas::hoverTextChanged, m_hover, &QLabel::setText);
    connect(m_canvas, &PixelLayoutCanvas::toolChanged, this, [this](PixelLayoutCanvas::Tool t) {
        if(QAction *action = m_toolActions.value(int(t)))
            action->setChecked(true);
    });

    connect(m_sources, &QListWidget::itemSelectionChanged, this, &PixelLayoutEditorWidget::sourceRowsChosen);
    connect(m_sources, &QListWidget::itemClicked, this, &PixelLayoutEditorWidget::sourceRowsChosen);
    connect(m_groups, &QListWidget::itemSelectionChanged, this, &PixelLayoutEditorWidget::groupRowsChosen);
    connect(m_groups, &QListWidget::itemClicked, this, &PixelLayoutEditorWidget::groupRowsChosen);
    connect(m_groups, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        if(m_syncing || !m_layout)
            return;
        PixelLayoutGroup group = m_layout->group(item->data(Qt::UserRole).toByteArray());
        const QString name = item->text().trimmed();
        if(group.uniqueId.isEmpty() || name.isEmpty() || name == group.name)
            return;
        group.name = name;
        beginEdit();
        m_layout->updateGroup(group);
        endEdit("Rename Group");
    });
    connect(addSource, &QPushButton::clicked, this, &PixelLayoutEditorWidget::addSourcesMenu);
    connect(removeSource, &QPushButton::clicked, this, &PixelLayoutEditorWidget::removeSelectedSources);
    connect(newGroup, &QPushButton::clicked, this, &PixelLayoutEditorWidget::newGroupFromSelection);
    connect(setGroup, &QPushButton::clicked, this, &PixelLayoutEditorWidget::setGroupToSelection);
    connect(reverseGroup, &QPushButton::clicked, this, &PixelLayoutEditorWidget::reverseGroups);
    connect(deleteGroup, &QPushButton::clicked, this, &PixelLayoutEditorWidget::deleteGroups);
    connect(m_selectionEdit, &QLineEdit::returnPressed, this, &PixelLayoutEditorWidget::selectionTextEdited);

    connect(t_layout, &PixelLayout::layoutModified, this, &PixelLayoutEditorWidget::refreshSources);
    connect(t_layout, &PixelLayout::groupsChanged, this, &PixelLayoutEditorWidget::refreshGroups);
    refreshSources();
    refreshGroups();
    refreshSelectionText();
}

PixelLayoutEditorWidget::~PixelLayoutEditorWidget() = default;

void PixelLayoutEditorWidget::buildActions()
{
    auto action = [this](const QString &text, const QKeySequence &shortcut, bool toolbar,
                         const std::function<void()> &fn) {
        auto *a = new QAction(text, this);
        if(!shortcut.isEmpty())
        {
            a->setShortcut(shortcut);
            a->setToolTip(QString("%1 (%2)").arg(text, shortcut.toString(QKeySequence::NativeText)));
        }
        a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        a->setProperty("toolbar", toolbar);
        connect(a, &QAction::triggered, this, fn);
        addAction(a);
        return a;
    };
    auto separator = [this]() {
        auto *s = new QAction(this);
        s->setSeparator(true);
        addAction(s);
    };

    // Tools.
    const QList<std::tuple<PixelLayoutCanvas::Tool, QString, QKeySequence>> tools = {
        {PixelLayoutCanvas::Tool_Select, "Select", QKeySequence("V")},
        {PixelLayoutCanvas::Tool_Line, "Line", QKeySequence("L")},
        {PixelLayoutCanvas::Tool_Arc, "Arc", QKeySequence("A")},
        {PixelLayoutCanvas::Tool_Circle, "Circle", QKeySequence("C")},
        {PixelLayoutCanvas::Tool_Grid, "Grid", QKeySequence("G")},
        {PixelLayoutCanvas::Tool_Honeycomb, "Honeycomb", QKeySequence("H")},
        {PixelLayoutCanvas::Tool_BeeEye, "Bee Eye", QKeySequence("B")},
    };
    for(const auto &[tool, name, key] : tools)
    {
        const auto t = tool;
        QAction *a = action(name, key, true, [this, t]() { m_canvas->setTool(t); });
        a->setCheckable(true);
        a->setChecked(t == PixelLayoutCanvas::Tool_Select);
        m_toolGroup->addAction(a);
        m_toolActions.insert(int(t), a);
    }
    separator();

    // What clicking a pixel picks.
    auto *pickLabel = new QWidgetAction(this);
    pickLabel->setDefaultWidget(new QLabel(" Pick: "));
    pickLabel->setProperty("toolbar", true);
    addAction(pickLabel);
    auto *pickGroup = new QActionGroup(this);
    pickGroup->setExclusive(true);
    const QList<std::tuple<PixelLayoutCanvas::SelectMode, QString, QKeySequence, QString>> modes = {
        {PixelLayoutCanvas::Select_Source, "Source", QKeySequence("1"), "Clicking a pixel selects its whole strip or fixture"},
        {PixelLayoutCanvas::Select_Group, "Group", QKeySequence("2"), "Clicking a pixel selects the group it's in (its source if it's in none)"},
        {PixelLayoutCanvas::Select_Pixel, "Pixel", QKeySequence("3"), "Clicking selects single pixels; Shift-click selects a run along the strip"},
    };
    for(const auto &[mode, name, key, tip] : modes)
    {
        const auto m = mode;
        QAction *a = action(name, key, true, [this, m]() { m_canvas->setSelectMode(m); });
        a->setCheckable(true);
        a->setChecked(m == m_canvas->selectMode());
        a->setToolTip(QString("%1 (%2). Alt-click always picks one pixel.").arg(tip, key.toString(QKeySequence::NativeText)));
        pickGroup->addAction(a);
    }
    separator();

    QAction *undo = m_undo->createUndoAction(this, "Undo");
    undo->setShortcut(QKeySequence::Undo);
    QAction *redo = m_undo->createRedoAction(this, "Redo");
    redo->setShortcut(QKeySequence::Redo);
    for(QAction *a : {undo, redo})
    {
        a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        a->setProperty("toolbar", true);
        addAction(a);
    }
    separator();

    action("Reverse", QKeySequence("R"), true, [this]() {
        applyToSelection("Reverse Order", [](const QVector<QPointF> &p) { auto r = p; std::reverse(r.begin(), r.end()); return r; });
    })->setToolTip("Reverse the selection's order: the first pixel takes the last one's place (R)");
    action("Flip H", QKeySequence("Shift+H"), true, [this]() {
        applyToSelection("Flip Horizontally", [](const QVector<QPointF> &p) { return flip(p, Qt::Horizontal); });
    });
    action("Flip V", QKeySequence("Shift+V"), true, [this]() {
        applyToSelection("Flip Vertically", [](const QVector<QPointF> &p) { return flip(p, Qt::Vertical); });
    });
    action("Distribute", QKeySequence("D"), true, [this]() {
        applyToSelection("Distribute Evenly", [](const QVector<QPointF> &p) { return distribute(p); });
    })->setToolTip("Space the selection evenly along the path it makes, in order (D)");
    action("Snap", QKeySequence(), true, [this]() {
        applyToSelection("Snap to Grid", [](const QVector<QPointF> &p) { return snap(p, 0.01); });
    })->setToolTip("Snap the selection to the 0.01 grid");
    separator();
    action("Fit", QKeySequence("F"), true, [this]() { m_canvas->fitView(); });
    QAction *indices = action("Numbers", QKeySequence("I"), true, [](){});
    indices->setCheckable(true);
    indices->setToolTip("Show pixel numbers along each strip, even zoomed out (I). They show by themselves once zoomed in far enough.");
    connect(indices, &QAction::toggled, m_canvas, &PixelLayoutCanvas::setShowIndices);

    // Select menu.
    auto *selectMenu = m_selectMenu = new QMenu(this);
    auto menuAction = [this](QMenu *menu, const QString &text, const QKeySequence &key, const std::function<void()> &fn) {
        QAction *a = menu->addAction(text, this, fn);
        if(!key.isEmpty())
        {
            a->setShortcut(key);
            a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
            addAction(a);   // so the shortcut works without opening the menu
        }
        return a;
    };
    menuAction(selectMenu, "All", QKeySequence::SelectAll, [this]() { m_canvas->setSelection(allPixels(m_layout)); });
    menuAction(selectMenu, "None", QKeySequence("Ctrl+Shift+A"), [this]() { m_canvas->setSelection({}); });
    menuAction(selectMenu, "Invert", QKeySequence("Ctrl+Shift+I"), [this]() { invertSelection(); });
    selectMenu->addSeparator();
    menuAction(selectMenu, "Every Nth...", QKeySequence(), [this]() { selectEveryNth(); });
    menuAction(selectMenu, "Grow Along Strip", QKeySequence("="), [this]() { growSelection(true); });
    menuAction(selectMenu, "Shrink Along Strip", QKeySequence("-"), [this]() { growSelection(false); });

    auto *alignMenu = m_alignMenu = new QMenu(this);
    const QList<QPair<QString, Align>> aligns = {
        {"Left", AlignLeft}, {"Centre Horizontally", AlignHCenter}, {"Right", AlignRight},
        {"Top", AlignTop}, {"Centre Vertically", AlignVCenter}, {"Bottom", AlignBottom}};
    for(const auto &entry : aligns)
    {
        const Align how = entry.second;
        alignMenu->addAction(entry.first, this, [this, how, name = entry.first]() {
            applyToSelection("Align " + name, [how](const QVector<QPointF> &p) { return align(p, how); });
        });
    }
}

// ---- Undo -----------------------------------------------------------------------

PixelLayoutEditorWidget::State PixelLayoutEditorWidget::captureState() const
{
    State state;
    if(!m_layout)
        return state;
    for(auto *sourceLayout : m_layout->sourceLayouts())
        if(sourceLayout->source())
            state.positions.insert(sourceLayout->source()->sourceUniqueId(), sourceLayout->pixelPositions());
    state.groups = m_layout->groups();
    return state;
}

void PixelLayoutEditorWidget::applyState(const State &t_state)
{
    if(!m_layout)
        return;
    for(auto it = t_state.positions.cbegin(); it != t_state.positions.cend(); ++it)
    {
        PixelSourceLayout *sourceLayout = m_layout->sourceLayoutFor(it.key());
        if(!sourceLayout)
            continue;   // removed since
        QVector<QPair<int, QPointF>> values;
        values.reserve(it.value().size());
        for(int i = 0; i < it.value().size(); ++i)
            values.append({i, it.value()[i]});
        sourceLayout->setPixelPositions(values);
    }
    m_layout->setGroups(t_state.groups);
    m_canvas->sanitizeSelection();
    m_canvas->update();
}

void PixelLayoutEditorWidget::beginEdit()
{
    if(m_editDepth++ == 0)
        m_editBefore = captureState();
}

void PixelLayoutEditorWidget::endEdit(const QString &t_description, int t_mergeId)
{
    if(m_editDepth == 0 || --m_editDepth > 0)
        return;
    State after = captureState();
    if(after == m_editBefore)
        return;
    m_undo->push(new StateCommand(this, m_editBefore, after, t_description, t_mergeId));
}

void PixelLayoutEditorWidget::applyToSelection(const QString &t_name,
                                               const std::function<QVector<QPointF>(const QVector<QPointF> &)> &t_fn)
{
    if(m_canvas->selection().isEmpty())
        return;
    beginEdit();
    m_canvas->setSelectionPositions(t_fn(m_canvas->selectionPositions()));
    endEdit(t_name);
}

// ---- Selection ------------------------------------------------------------------

void PixelLayoutEditorWidget::refreshSelectionText()
{
    const auto &selection = m_canvas->selection();
    if(!m_selectionEdit->hasFocus())
    {
        m_selectionEdit->setText(describe(selection));
        m_selectionEdit->setCursorPosition(0);
    }
    m_selectionEdit->setStyleSheet(QString());
    m_selectionEdit->setToolTip(QString());
    m_selectionCount->setText(QString("%1 pixel%2").arg(selection.size()).arg(selection.size() == 1 ? "" : "s"));
}

void PixelLayoutEditorWidget::selectionTextEdited()
{
    bool ok = false;
    QString error;
    const auto selection = parse(m_selectionEdit->text(), m_layout, &ok, &error);
    if(!ok)
    {
        m_selectionEdit->setStyleSheet("QLineEdit { border: 1px solid #d04040; }");
        m_selectionEdit->setToolTip(error);
        m_hover->setText(error);
        return;
    }
    m_canvas->setSelection(selection);
    m_selectionEdit->clearFocus();
    refreshSelectionText();
    m_canvas->setFocus();
}

void PixelLayoutEditorWidget::invertSelection()
{
    QVector<PixelRef> next;
    for(const auto &r : allPixels(m_layout))
        if(!m_canvas->isSelected(r))
            next.append(r);
    m_canvas->setSelection(next);
}

void PixelLayoutEditorWidget::selectEveryNth()
{
    const auto &selection = m_canvas->selection();
    if(selection.size() < 2)
        return;
    bool ok = false;
    const int n = QInputDialog::getInt(this, "Every Nth Pixel", "Keep every Nth pixel of the selection, N =", 2, 2, 10000, 1, &ok);
    if(!ok)
        return;
    QVector<PixelRef> next;
    for(int i = 0; i < selection.size(); i += n)
        next.append(selection[i]);
    m_canvas->setSelection(next);
}

void PixelLayoutEditorWidget::growSelection(bool t_grow)
{
    const auto &selection = m_canvas->selection();
    QVector<PixelRef> next;
    if(t_grow)
    {
        next = selection;
        for(const auto &r : selection)
            for(int d : {-1, 1})
            {
                const PixelRef n{r.layout, r.index + d};
                if(n.index >= 0 && n.index < r.layout->pixelCount() && !m_canvas->isSelected(n))
                    next.append(n);
            }
    }
    else
    {
        for(const auto &r : selection)
            if(m_canvas->isSelected({r.layout, r.index - 1}) && m_canvas->isSelected({r.layout, r.index + 1}))
                next.append(r);
    }
    m_canvas->setSelection(next);
}

// ---- Sources --------------------------------------------------------------------

void PixelLayoutEditorWidget::refreshSources()
{
    if(!m_layout)
        return;
    m_syncing = true;
    m_sources->clear();
    const auto &sources = m_layout->sourceLayouts();
    for(int i = 0; i < sources.size(); ++i)
    {
        auto *item = new QListWidgetItem(swatch(swatchColor(i)),
                                         QString("%1  (%2 px)").arg(sourceName(sources[i])).arg(sources[i]->pixelCount()));
        m_sources->addItem(item);

        // Repaint when the strip itself changes (its pixel count, say).
        if(auto *object = dynamic_cast<SceneObject*>(sources[i]->source()))
        {
            connect(object, &SceneObject::metadataChanged, this, &PixelLayoutEditorWidget::refreshSources, Qt::UniqueConnection);
            connect(object, &SceneObject::metadataChanged, m_canvas, &PixelLayoutCanvas::sanitizeSelection, Qt::UniqueConnection);
        }
        connect(sources[i], &PixelSourceLayout::pixelPositionsChanged, m_canvas, qOverload<>(&QWidget::update), Qt::UniqueConnection);
    }
    m_syncing = false;
    m_canvas->sanitizeSelection();
    m_canvas->update();
}

void PixelLayoutEditorWidget::sourceRowsChosen()
{
    if(m_syncing || !m_layout)
        return;
    QVector<PixelRef> next;
    const auto &sources = m_layout->sourceLayouts();
    QList<int> rows;
    for(const QModelIndex &index : m_sources->selectionModel()->selectedRows())
        rows << index.row();
    std::sort(rows.begin(), rows.end());
    for(int row : rows)
        if(row < sources.size())
            next += sourcePixels(sources[row]);
    m_syncing = true;
    {
        QSignalBlocker blocker(m_groups);
        m_groups->clearSelection();
    }
    m_canvas->setSelection(next);
    m_syncing = false;
}

bool PixelLayoutEditorWidget::isAlreadyAdded(SceneObject *t_object) const
{
    for(auto *source : m_layout->sources())
    {
        if(auto *fixtureSource = dynamic_cast<FixturePixelSource*>(source))
        {
            if(fixtureSource->fixture() == t_object)
                return true;
        }
        else if(dynamic_cast<SceneObject*>(source) == t_object)
            return true;
    }
    return false;
}

void PixelLayoutEditorWidget::addSceneObject(SceneObject *t_object)
{
    if(!m_layout || !t_object || isAlreadyAdded(t_object))
        return;

    PixelSource *source = nullptr;
    if(auto *fixture = dynamic_cast<Fixture*>(t_object))
    {
        auto capabilities = fixture->findCapability(Capability_Color);
        if(!capabilities.isEmpty())
            source = new FixturePixelSource(capabilities);
    }
    else
        source = dynamic_cast<PixelSource*>(t_object);
    if(!source)
        return;

    auto *sourceLayout = new PixelSourceLayout(source);
    // A new source goes in a line of its own below the others, rather than
    // on top of them.
    const int row = m_layout->sourceLayouts().size();
    const double y = 0.08 + std::fmod(row * 0.08, 0.84);
    const auto points = line(sourceLayout->pixelCount(), QPointF(0.05, y), QPointF(0.95, y));
    QVector<QPair<int, QPointF>> values;
    for(int i = 0; i < points.size(); ++i)
        values.append({i, points[i]});
    sourceLayout->setPixelPositions(values);

    m_layout->addSource(sourceLayout);
    m_canvas->setSelection(sourcePixels(sourceLayout));
}

void PixelLayoutEditorWidget::addSourcesMenu()
{
    if(!photonApp->project())
        return;
    QMenu menu;
    for(SceneObject *object : SceneIterator::ToList(photonApp->project()->sceneRoot()))
    {
        bool usable = false;
        if(auto *fixture = dynamic_cast<Fixture*>(object))
            usable = !fixture->findCapability(Capability_Color).isEmpty();
        else
            usable = dynamic_cast<PixelSource*>(object) != nullptr;
        if(!usable)
            continue;
        QAction *a = menu.addAction(object->name(), this, [this, object]() { addSceneObject(object); });
        a->setEnabled(!isAlreadyAdded(object));
    }
    if(menu.isEmpty())
        menu.addAction("No light strips or colour fixtures in the project")->setEnabled(false);
    menu.exec(QCursor::pos());
}

void PixelLayoutEditorWidget::removeSelectedSources()
{
    QList<int> rows;
    for(const QModelIndex &index : m_sources->selectionModel()->selectedRows())
        rows << index.row();
    std::sort(rows.begin(), rows.end(), std::greater<int>());
    if(rows.isEmpty())
        return;
    m_canvas->setSelection({});
    for(int row : rows)
    {
        if(row >= m_layout->sourceLayouts().size())
            continue;
        PixelSourceLayout *sourceLayout = m_layout->sourceLayouts()[row];
        PixelSource *source = sourceLayout->source();
        m_layout->removeSource(sourceLayout);
        // The layout made the wrapper (and a fixture's source); a strip
        // belongs to the scene.
        delete sourceLayout;
        if(dynamic_cast<FixturePixelSource*>(source))
            delete source;
    }
    // Undo can't bring a source back; drop history that refers to it.
    m_undo->clear();
}

void PixelLayoutEditorWidget::dragEnterEvent(QDragEnterEvent *t_event)
{
    if(t_event->mimeData()->hasFormat(SceneObject::SceneObjectMime))
        t_event->acceptProposedAction();
}

void PixelLayoutEditorWidget::dragMoveEvent(QDragMoveEvent *t_event)
{
    if(t_event->mimeData()->hasFormat(SceneObject::SceneObjectMime))
        t_event->acceptProposedAction();
}

void PixelLayoutEditorWidget::dropEvent(QDropEvent *t_event)
{
    if(!t_event->mimeData()->hasFormat(SceneObject::SceneObjectMime))
        return;
    for(SceneObject *object : decodeSceneObjectMime(t_event->mimeData()))
        addSceneObject(object);
    t_event->acceptProposedAction();
}

// ---- Groups ---------------------------------------------------------------------

void PixelLayoutEditorWidget::refreshGroups()
{
    if(!m_layout)
        return;
    const QVector<QByteArray> chosen = selectedGroupIds();
    m_syncing = true;
    m_groups->clear();
    for(const auto &group : m_layout->groups())
    {
        auto *item = new QListWidgetItem(group.name);
        item->setData(Qt::UserRole, group.uniqueId);
        item->setFlags(item->flags() | Qt::ItemIsEditable);
        const auto pixels = groupPixels(m_layout, group);
        item->setToolTip(QString("%1 pixels: %2").arg(pixels.size()).arg(describe(pixels)));
        m_groups->addItem(item);
        if(chosen.contains(group.uniqueId))
            item->setSelected(true);
    }
    m_syncing = false;
}

QVector<QByteArray> PixelLayoutEditorWidget::selectedGroupIds() const
{
    QVector<QByteArray> ids;
    QList<int> rows;
    for(const QModelIndex &index : m_groups->selectionModel()->selectedRows())
        rows << index.row();
    std::sort(rows.begin(), rows.end());
    for(int row : rows)
        ids.append(m_groups->item(row)->data(Qt::UserRole).toByteArray());
    return ids;
}

void PixelLayoutEditorWidget::groupRowsChosen()
{
    if(m_syncing || !m_layout)
        return;
    QVector<PixelRef> next;
    for(const QByteArray &id : selectedGroupIds())
        next += groupPixels(m_layout, m_layout->group(id));
    m_syncing = true;
    {
        QSignalBlocker blocker(m_sources);
        m_sources->clearSelection();
    }
    m_canvas->setSelection(next);
    m_syncing = false;
}

void PixelLayoutEditorWidget::newGroupFromSelection()
{
    if(m_canvas->selection().isEmpty())
        return;
    PixelLayoutGroup group;
    group.uniqueId = QUuid::createUuid().toByteArray();
    group.name = QString("Group %1").arg(m_layout->groups().size() + 1);
    group.runs = toRuns(m_canvas->selection());
    beginEdit();
    m_layout->addGroup(group);
    endEdit("New Group");

    // Select its row (so it's renamed straight away) without reselecting.
    for(int i = 0; i < m_groups->count(); ++i)
    {
        if(m_groups->item(i)->data(Qt::UserRole).toByteArray() == group.uniqueId)
        {
            m_syncing = true;
            m_groups->setCurrentRow(i);
            m_syncing = false;
            m_groups->editItem(m_groups->item(i));
        }
    }
}

void PixelLayoutEditorWidget::setGroupToSelection()
{
    const auto ids = selectedGroupIds();
    if(ids.size() != 1 || m_canvas->selection().isEmpty())
        return;
    PixelLayoutGroup group = m_layout->group(ids.first());
    group.runs = toRuns(m_canvas->selection());
    beginEdit();
    m_layout->updateGroup(group);
    endEdit("Set Group Pixels");
}

void PixelLayoutEditorWidget::reverseGroups()
{
    beginEdit();
    for(const QByteArray &id : selectedGroupIds())
    {
        PixelLayoutGroup group = m_layout->group(id);
        std::reverse(group.runs.begin(), group.runs.end());
        for(auto &run : group.runs)
            std::swap(run.first, run.last);
        m_layout->updateGroup(group);
    }
    endEdit("Reverse Group");
}

void PixelLayoutEditorWidget::deleteGroups()
{
    beginEdit();
    for(const QByteArray &id : selectedGroupIds())
        m_layout->removeGroup(id);
    endEdit("Delete Group");
}

} // namespace photon
