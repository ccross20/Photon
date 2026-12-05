#ifndef PHOTON_PIXELSFROMLAYOUTGROUPNODE_H
#define PHOTON_PIXELSFROMLAYOUTGROUPNODE_H

#include "model/node.h"
#include "photon-global.h"

namespace photon {

// A pixel layout group's pixels, in the group's order, for a Pixel Graph -
// so a run across two strips is one sequence.
class PHOTONCORE_EXPORT PixelsFromLayoutGroupNode : public keira::Node
{
public:
    const static QByteArray GroupParam;
    const static QByteArray PixelsOutput;

    PixelsFromLayoutGroupNode();
    ~PixelsFromLayoutGroupNode();

    void createParameters() override;
    void evaluate(keira::EvaluationContext *) const override;

    static keira::NodeInformation info();

    // The Group parameter's value for a group: "<layout id>|<group id>".
    static QString groupKey(const QByteArray &layoutId, const QByteArray &groupId);

private:
    class Impl;
    Impl *m_impl;
};

} // namespace photon

#endif // PHOTON_PIXELSFROMLAYOUTGROUPNODE_H
