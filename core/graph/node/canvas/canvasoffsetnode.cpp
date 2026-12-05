#include "canvasoffsetnode.h"
#include "graph/parameter/point2dparameter.h"

namespace photon {

const QByteArray CanvasOffsetNode::Input = "input";
const QByteArray CanvasOffsetNode::Offset = "offset";
const QByteArray CanvasOffsetNode::UndefinedAreas = "undefinedAreas";
const QByteArray CanvasOffsetNode::Output = "output";

keira::NodeInformation CanvasOffsetNode::info()
{
    keira::NodeInformation toReturn([](){return new CanvasOffsetNode;});
    toReturn.name = "Offset";
    toReturn.nodeId = "photon.canvas.offset";
    toReturn.categories = {"Canvas"};
    toReturn.graphs = QByteArrayList{"canvas"};

    return toReturn;
}

CanvasOffsetNode::CanvasOffsetNode() : BaseCanvasNode("photon.canvas.offset")
{
    setName("Offset");
}

void CanvasOffsetNode::createParameters()
{
    m_input = new RhiTextureParameter(Input, "Canvas", RhiTextureData{}, keira::AllowSingleInput);
    addParameter(m_input);

    // A fraction of the canvas: 0.5 moves it half its width/height, whatever
    // the canvas resolution.
    m_offset = new Point2DParameter(Offset, "Offset", QPointF(0.0, 0.0));
    addParameter(m_offset);

    m_mode = new keira::OptionParameter(UndefinedAreas, "Undefined Areas",
        {"Wrap Around", "Repeat Edge Pixels", "Transparent"}, Mode_Wrap);
    addParameter(m_mode);

    m_outputParam = new RhiTextureParameter(Output, "Canvas", RhiTextureData{}, keira::AllowMultipleOutput);
    addParameter(m_outputParam);
}

QVector<RhiTextureData> CanvasOffsetNode::inputs() const
{
    return { m_input->value().value<RhiTextureData>() };
}

void CanvasOffsetNode::writeUniforms(QByteArray &out, const QSize &size) const
{
    // Every canvas node renders at the canvas resolution, so `size` is the
    // input's size too - the shader needs it to step between texels.
    float *f = reinterpret_cast<float *>(out.data());
    const QPointF offset = m_offset->value().toPointF();
    f[0] = float(offset.x());
    f[1] = float(offset.y());
    f[2] = float(m_mode->value().toInt());
    f[3] = 0.0f;
    f[4] = float(size.width());
    f[5] = float(size.height());
    f[6] = 0.0f;
    f[7] = 0.0f;
}

} // namespace photon
