#include <QHBoxLayout>
#include <QLabel>
#include <QSpinBox>
#include <QVBoxLayout>
#include "dmxviewerpanel.h"
#include "gui/dmxviewer/dmxviewercells.h"
#include "photoncore.h"
#include "project/project.h"
#include "graph/bus/busgraph.h"
#include "graph/bus/busevaluator.h"
#include "graph/bus/dmxwriternode.h"
#include "model/parameter/parameter.h"
#include "data/dmxmatrix.h"

namespace photon {

class DMXViewerPanel::Impl
{
public:
    DMXViewerCells *cells;
};

DMXViewerPanel::DMXViewerPanel() : Panel("photon.dmx-viewer"),m_impl(new Impl)
{
    m_impl->cells = new DMXViewerCells;

    auto *universeSpin = new QSpinBox;
    universeSpin->setRange(1, int(DMXMatrix::MaxUniverses));
    connect(universeSpin, &QSpinBox::valueChanged, m_impl->cells, &DMXViewerCells::setUniverse);

    auto *toolbar = new QHBoxLayout;
    toolbar->setContentsMargins(5, 5, 5, 0);
    toolbar->addWidget(new QLabel("Universe"));
    toolbar->addWidget(universeSpin);
    toolbar->addStretch();

    auto *panelWidget = new QWidget;
    auto *layout = new QVBoxLayout(panelWidget);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(toolbar);
    layout->addWidget(m_impl->cells, 1);
    setPanelWidget(panelWidget);
    setName("DMX Viewer");

    connect(photonApp->busEvaluator(), &BusEvaluator::evaluationCompleted, this, &DMXViewerPanel::tick);
}

DMXViewerPanel::~DMXViewerPanel()
{
    delete m_impl;
}

void DMXViewerPanel::tick()
{
    auto outputNode = dynamic_cast<DMXWriterNode*>(photonApp->project()->bus()->findNode("output"));

    if(outputNode)
    {
        auto dmxParam = outputNode->findParameter(DMXWriterNode::InputDMX);
        if(dmxParam)
            m_impl->cells->setData(dmxParam->value().value<DMXMatrix>());
    }

}

} // namespace photon
