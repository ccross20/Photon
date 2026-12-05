#ifndef PHOTON_CANVASOFFSETNODE_H
#define PHOTON_CANVASOFFSETNODE_H

#include "basecanvasnode.h"
#include "model/parameter/optionparameter.h"

namespace photon {

class Point2DParameter;

// Canvas effect node, like Photoshop's Offset filter: slides the canvas by a
// fraction of its size, and fills the area it uncovers by wrapping the
// canvas around, repeating its edge pixels, or leaving it transparent.
class PHOTONCORE_EXPORT CanvasOffsetNode : public BaseCanvasNode
{
public:
    const static QByteArray Input;
    const static QByteArray Offset;
    const static QByteArray UndefinedAreas;
    const static QByteArray Output;

    // Undefined Areas options, in dropdown order (offset.frag matches these).
    enum Mode { Mode_Wrap = 0, Mode_RepeatEdge, Mode_Transparent };

    CanvasOffsetNode();

    void createParameters() override;
    static keira::NodeInformation info();

protected:
    QByteArray fragmentShaderName() const override { return "offset"; }
    quint32 uniformSize() const override { return 32; }   // 2 * vec4
    void writeUniforms(QByteArray &out, const QSize &size) const override;
    QVector<RhiTextureData> inputs() const override;

private:
    RhiTextureParameter *m_input = nullptr;
    Point2DParameter *m_offset = nullptr;
    keira::OptionParameter *m_mode = nullptr;
};

} // namespace photon

#endif // PHOTON_CANVASOFFSETNODE_H
