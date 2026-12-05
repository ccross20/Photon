#include <QHash>
#include <QTimer>
#include "pixellayoutpanel.h"
#include "pixellayouteditorwidget.h"
#include "pixel/pixellayout.h"
#include "pixel/pixellayoutcollection.h"
#include "photoncore.h"
#include "project/project.h"
#include "DockWidget.h"
#include "project/projectresource.h"

namespace photon {

const QByteArray PixelLayoutPanel::PanelId = "photon.pixel-layout";

namespace {
// The open editor for each layout.
QHash<PixelLayout*, QPointer<PixelLayoutPanel>> &openPanels()
{
    static QHash<PixelLayout*, QPointer<PixelLayoutPanel>> panels;
    return panels;
}
}

PixelLayoutPanel::PixelLayoutPanel() : Panel(PanelId)
{
    setName("Pixel Layout");
}

PixelLayoutPanel::~PixelLayoutPanel()
{
    for(auto it = openPanels().begin(); it != openPanels().end();)
        it = (it.value() == this || it.value().isNull()) ? openPanels().erase(it) : std::next(it);
}

void PixelLayoutPanel::edit(PixelLayout *t_layout)
{
    if(!t_layout)
        return;
    if(PixelLayoutPanel *open = openPanels().value(t_layout))
    {
        photonApp->gui()->bringPanelToFront(open);
        open->window()->raise();
        open->window()->activateWindow();
        return;
    }
    auto *panel = static_cast<PixelLayoutPanel*>(photonApp->gui()->createFloatingPanel(PanelId));
    if(!panel)
        return;
    panel->setPixelLayout(t_layout);
    openPanels().insert(t_layout, panel);
}

void PixelLayoutPanel::setPixelLayout(PixelLayout *t_layout)
{
    m_layout = t_layout;
    setName("Pixel Layout: " + t_layout->name());
    connect(t_layout->resourceNotifier(), &ProjectResourceNotifier::resourceChanged, this, [this]() {
        if(m_layout)
            setName("Pixel Layout: " + m_layout->name());
    });

    m_editor = new PixelLayoutEditorWidget(t_layout);
    setPanelWidget(m_editor);

    // Close with the layout.
    connect(t_layout, &QObject::destroyed, this, &PixelLayoutPanel::closePanel);
    if(Project *project = photonApp->project())
    {
        connect(project->pixelLayouts(), &PixelLayoutCollection::layoutWillBeRemoved, this,
                [this](PixelLayout *removed) { if(removed == m_layout) closePanel(); });
    }
}

void PixelLayoutPanel::closePanel()
{
    openPanels().remove(m_layout);
    // Off the stack: this may be running inside the layout's own teardown.
    QTimer::singleShot(0, this, [this]() {
        if(dockWidget())
            dockWidget()->closeDockWidget();
    });
    if(m_editor)
        m_editor->setEnabled(false);
}

void PixelLayoutPanel::projectWillClose(Project *)
{
    closePanel();
}

} // namespace photon
