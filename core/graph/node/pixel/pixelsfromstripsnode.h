#ifndef PHOTON_PIXELSFROMSTRIPSNODE_H
#define PHOTON_PIXELSFROMSTRIPSNODE_H

#include "model/node.h"
#include "photon-global.h"
#include "graph/parameter/pixellistparameter.h"

namespace photon {

// Lists the pixels of the project's light strips, for a Pixel Graph (or the
// pixel list nodes) to work on. Each strip's pixels come in order, strips in
// scene order.
class PHOTONCORE_EXPORT PixelsFromStripsNode : public keira::Node
{
public:
    const static QByteArray StripParam;
    const static QByteArray TagsParam;
    const static QByteArray PixelsOutput;

    PixelsFromStripsNode();
    ~PixelsFromStripsNode();

    void createParameters() override;
    void evaluate(keira::EvaluationContext *) const override;

    static keira::NodeInformation info();

    // The pixels of t_project's strips. An empty t_stripId means every strip;
    // a strip must carry all of t_tags (case-insensitive) to be included.
    static QVector<PixelParameterData> collect(Project *t_project, const QByteArray &t_stripId,
                                               const QStringList &t_tags);

private:
    class Impl;
    Impl *m_impl;
};

} // namespace photon

#endif // PHOTON_PIXELSFROMSTRIPSNODE_H
