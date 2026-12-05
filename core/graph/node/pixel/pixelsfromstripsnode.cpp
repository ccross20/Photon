#include "pixelsfromstripsnode.h"
#include "model/parameter/stringoptionparameter.h"
#include "graph/parameter/tagsparameter.h"
#include "pixel/pixelstrip.h"
#include "scene/sceneiterator.h"
#include "photoncore.h"
#include "project/project.h"

namespace photon {

const QByteArray PixelsFromStripsNode::StripParam = "strip";
const QByteArray PixelsFromStripsNode::TagsParam = "tags";
const QByteArray PixelsFromStripsNode::PixelsOutput = "pixelsOut";

class PixelsFromStripsNode::Impl
{
public:
    keira::StringOptionParameter *stripParam;
    TagsParameter *tagsParam;
    PixelListParameter *pixelsParam;
};

keira::NodeInformation PixelsFromStripsNode::info()
{
    keira::NodeInformation toReturn([](){return new PixelsFromStripsNode;});
    toReturn.name = "Pixels from Strips";
    toReturn.nodeId = "photon.pixels.from-strips";
    toReturn.categories = {"Pixel"};

    return toReturn;
}

PixelsFromStripsNode::PixelsFromStripsNode() : keira::Node("photon.pixels.from-strips"), m_impl(new Impl)
{
    setName("Pixels from Strips");
}

PixelsFromStripsNode::~PixelsFromStripsNode()
{
    delete m_impl;
}

void PixelsFromStripsNode::createParameters()
{
    // Keyed by uniqueId so renaming a strip doesn't break the pick.
    m_impl->stripParam = new keira::StringOptionParameter(StripParam, "Strip", {}, 0);
    m_impl->stripParam->setOptionLambda([]() {
        QVector<std::pair<QString, QString>> options;
        options.append(std::pair<QString, QString>("(all strips)", QString()));
        if(Project *project = photonApp->project())
        {
            for(SceneObject *object : SceneIterator::ToList(project->sceneRoot()))
            {
                if(dynamic_cast<PixelStrip*>(object))
                    options.append(std::pair<QString, QString>(object->name(), QString::fromUtf8(object->uniqueId())));
            }
        }
        return options;
    });
    addParameter(m_impl->stripParam);

    // Space-separated; a strip must carry all of them. Empty = any.
    m_impl->tagsParam = new TagsParameter(TagsParam, "Tags", "", 0);
    addParameter(m_impl->tagsParam);

    m_impl->pixelsParam = new PixelListParameter(PixelsOutput, "Pixels", {}, keira::AllowMultipleOutput);
    addParameter(m_impl->pixelsParam);
}

QVector<PixelParameterData> PixelsFromStripsNode::collect(Project *t_project, const QByteArray &t_stripId,
                                                          const QStringList &t_tags)
{
    QVector<PixelParameterData> results;
    if(!t_project)
        return results;

    for(SceneObject *object : SceneIterator::ToList(t_project->sceneRoot()))
    {
        auto *strip = dynamic_cast<PixelStrip*>(object);
        if(!strip)
            continue;
        if(!t_stripId.isEmpty() && strip->uniqueId() != t_stripId)
            continue;

        const QStringList have = strip->tags();
        const bool tagged = std::all_of(t_tags.cbegin(), t_tags.cend(), [&have](const QString &tag) {
            return have.contains(tag, Qt::CaseInsensitive);
        });
        if(!tagged)
            continue;

        const int count = strip->pixelCount();
        results.reserve(results.size() + count);
        for(int i = 0; i < count; ++i)
            results.append(PixelParameterData(strip->uniqueId(), i));
    }
    return results;
}

void PixelsFromStripsNode::evaluate(keira::EvaluationContext *) const
{
    const QByteArray stripId = m_impl->stripParam->value().toString().toUtf8();
    const QStringList tags = m_impl->tagsParam->value().toString().split(' ', Qt::SkipEmptyParts);
    m_impl->pixelsParam->setValue(QVariant::fromValue(collect(photonApp->project(), stripId, tags)));
}

} // namespace photon
