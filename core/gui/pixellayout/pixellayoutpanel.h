#ifndef PHOTON_PIXELLAYOUTPANEL_H
#define PHOTON_PIXELLAYOUTPANEL_H

#include <QPointer>
#include "gui/panel.h"
#include "pixel/pixellayout.h"
#include "photon-global.h"

namespace photon {

class PixelLayoutEditorWidget;

// The pixel layout editor, in a panel of its own that opens floating (and
// docks like any other). One per layout.
class PHOTONCORE_EXPORT PixelLayoutPanel : public Panel
{
    Q_OBJECT
public:
    static const QByteArray PanelId;

    PixelLayoutPanel();
    ~PixelLayoutPanel() override;

    // Opens the editor for t_layout, or brings its open one to the front.
    static void edit(PixelLayout *t_layout);

    PixelLayout *pixelLayout() const { return m_layout; }
    QSize sizeHint() const override { return QSize(1280, 820); }

protected:
    void projectWillClose(photon::Project *) override;

private:
    void setPixelLayout(PixelLayout *);
    void closePanel();

    QPointer<PixelLayout> m_layout;
    PixelLayoutEditorWidget *m_editor = nullptr;
};

} // namespace photon

#endif // PHOTON_PIXELLAYOUTPANEL_H
