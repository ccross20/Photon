#include "pixelsfromlayoutgroupnode.h"
#include "model/parameter/stringoptionparameter.h"
#include "graph/parameter/pixellistparameter.h"
#include "pixel/pixellayout.h"
#include "pixel/pixellayoutcollection.h"
#include "photoncore.h"
#include "project/project.h"

namespace photon {

const QByteArray PixelsFromLayoutGroupNode::GroupParam = "group";
const QByteArray PixelsFromLayoutGroupNode::PixelsOutput = "pixelsOut";

class PixelsFromLayoutGroupNode::Impl
{
public:
    keira::StringOptionParameter *groupParam;
    PixelListParameter *pixelsParam;
};

keira::NodeInformation PixelsFromLayoutGroupNode::info()
{
    keira::NodeInformation toReturn([](){return new PixelsFromLayoutGroupNode;});
    toReturn.name = "Pixels from Layout Group";
    toReturn.nodeId = "photon.pixels.from-layout-group";
    toReturn.categories = {"Pixel"};

    return toReturn;
}

QString PixelsFromLayoutGroupNode::groupKey(const QByteArray &t_layoutId, const QByteArray &t_groupId)
{
    return QString::fromLatin1(t_layoutId) + '|' + QString::fromLatin1(t_groupId);
}

PixelsFromLayoutGroupNode::PixelsFromLayoutGroupNode() : keira::Node("photon.pixels.from-layout-group"), m_impl(new Impl)
{
    setName("Pixels from Layout Group");
}

PixelsFromLayoutGroupNode::~PixelsFromLayoutGroupNode()
{
    delete m_impl;
}

void PixelsFromLayoutGroupNode::createParameters()
{
    // Keyed by ids, so renaming the layout or group doesn't break the pick.
    m_impl->groupParam = new keira::StringOptionParameter(GroupParam, "Group", {}, 0);
    m_impl->groupParam->setOptionLambda([]() {
        QVector<std::pair<QString, QString>> options;
        options.append(std::pair<QString, QString>("(none)", QString()));
        if(Project *project = photonApp->project())
        {
            for(PixelLayout *layout : project->pixelLayouts()->layouts())
                for(const auto &group : layout->groups())
                    options.append(std::pair<QString, QString>(layout->name() + " / " + group.name,
                                                               groupKey(layout->uniqueId(), group.uniqueId)));
        }
        return options;
    });
    addParameter(m_impl->groupParam);

    m_impl->pixelsParam = new PixelListParameter(PixelsOutput, "Pixels", {}, keira::AllowMultipleOutput);
    addParameter(m_impl->pixelsParam);
}

void PixelsFromLayoutGroupNode::evaluate(keira::EvaluationContext *) const
{
    QVector<PixelParameterData> pixels;
    const QStringList key = m_impl->groupParam->value().toString().split('|');
    Project *project = photonApp->project();
    if(key.size() == 2 && project)
    {
        if(PixelLayout *layout = project->pixelLayouts()->findLayoutWithId(key[0].toLatin1()))
            pixels = layout->groupPixels(key[1].toLatin1());
    }
    m_impl->pixelsParam->setValue(QVariant::fromValue(pixels));
}

} // namespace photon
