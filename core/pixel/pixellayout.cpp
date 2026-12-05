#include "pixellayout.h"
#include "pixelsourcelayout.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QMutex>
#include <QPushButton>
#include <QUuid>
#include <QVBoxLayout>
#include "gui/resourceeditorwidget.h"
#include "gui/pixellayout/pixellayoutpanel.h"
#include "graph/parameter/pixellistparameter.h"
#include "pixel/pixelsource.h"
#include "pixel/fixturepixelsource.h"

namespace photon {

class PixelLayout::Impl
{
public:
    QVector<PixelSourceLayout*> sources;
    QString name;
    QByteArray uniqueId;

    mutable QMutex groupMutex;
    QVector<PixelLayoutGroup> groups;
};

PixelLayout::PixelLayout() : m_impl(new Impl)
{
    m_impl->uniqueId = QUuid::createUuid().toByteArray();
}

PixelLayout::~PixelLayout()
{
    delete m_impl;
}


QByteArray PixelLayout::uniqueId() const
{
    return m_impl->uniqueId;
}


void PixelLayout::addSource(PixelSourceLayout *t_sourceLayout)
{
    emit sourceWillBeAdded(t_sourceLayout,m_impl->sources.length() + 1);
    m_impl->sources.append(t_sourceLayout);
    emit sourceWasAdded(t_sourceLayout,m_impl->sources.length());
    emit layoutModified();
}

void PixelLayout::removeSource(PixelSourceLayout *t_sourceLayout)
{

    emit sourceWillBeRemoved(t_sourceLayout,m_impl->sources.indexOf(t_sourceLayout));
    m_impl->sources.removeOne(t_sourceLayout);
    emit sourceWasRemoved(t_sourceLayout,0);
    emit layoutModified();
}

const QVector<PixelSourceLayout*> &PixelLayout::sourceLayouts() const
{
    return m_impl->sources;
}

QVector<PixelSource*> PixelLayout::sources() const
{
    QVector<PixelSource*> results;

    for(auto source : m_impl->sources)
        results.append(source->source());
    return results;
}

QWidget *PixelLayout::createResourceEditor()
{
    // Name/tags, a summary, and the button that opens the full editor in its
    // own panel - the layout canvas is too big to work in here.
    auto *container = new QWidget;
    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(new ResourceEditorWidget(this));

    auto *summary = new QLabel;
    summary->setWordWrap(true);
    auto refresh = [this, summary]() {
        int pixels = 0;
        for(auto *source : m_impl->sources)
            pixels += source->pixelCount();
        const int groupCount = groups().size();
        summary->setText(QString("%1 source%2, %3 pixel%4, %5 group%6")
                             .arg(m_impl->sources.size()).arg(m_impl->sources.size() == 1 ? "" : "s")
                             .arg(pixels).arg(pixels == 1 ? "" : "s")
                             .arg(groupCount).arg(groupCount == 1 ? "" : "s"));
    };
    refresh();
    connect(this, &PixelLayout::layoutModified, summary, refresh);
    connect(this, &PixelLayout::groupsChanged, summary, refresh);
    layout->addWidget(summary);

    auto *edit = new QPushButton("Edit Layout...");
    connect(edit, &QPushButton::clicked, this, [this]() { PixelLayoutPanel::edit(this); });
    layout->addWidget(edit);
    return container;
}

PixelSourceLayout *PixelLayout::sourceLayoutFor(const QByteArray &t_sourceId) const
{
    for(auto *sourceLayout : m_impl->sources)
    {
        if(sourceLayout->source() && sourceLayout->source()->sourceUniqueId() == t_sourceId)
            return sourceLayout;
    }
    return nullptr;
}

QVector<PixelLayoutGroup> PixelLayout::groups() const
{
    QMutexLocker lock(&m_impl->groupMutex);
    return m_impl->groups;
}

PixelLayoutGroup PixelLayout::group(const QByteArray &t_groupId) const
{
    QMutexLocker lock(&m_impl->groupMutex);
    for(const auto &group : m_impl->groups)
        if(group.uniqueId == t_groupId)
            return group;
    return PixelLayoutGroup{};
}

void PixelLayout::setGroups(const QVector<PixelLayoutGroup> &t_groups)
{
    {
        QMutexLocker lock(&m_impl->groupMutex);
        if(m_impl->groups == t_groups)
            return;
        m_impl->groups = t_groups;
    }
    emit groupsChanged();
}

void PixelLayout::addGroup(const PixelLayoutGroup &t_group)
{
    PixelLayoutGroup group = t_group;
    if(group.uniqueId.isEmpty())
        group.uniqueId = QUuid::createUuid().toByteArray();
    {
        QMutexLocker lock(&m_impl->groupMutex);
        m_impl->groups.append(group);
    }
    emit groupsChanged();
}

void PixelLayout::updateGroup(const PixelLayoutGroup &t_group)
{
    {
        QMutexLocker lock(&m_impl->groupMutex);
        auto it = std::find_if(m_impl->groups.begin(), m_impl->groups.end(),
                               [&t_group](const PixelLayoutGroup &g){ return g.uniqueId == t_group.uniqueId; });
        if(it == m_impl->groups.end() || *it == t_group)
            return;
        *it = t_group;
    }
    emit groupsChanged();
}

void PixelLayout::removeGroup(const QByteArray &t_groupId)
{
    {
        QMutexLocker lock(&m_impl->groupMutex);
        const auto before = m_impl->groups.size();
        m_impl->groups.removeIf([&t_groupId](const PixelLayoutGroup &g){ return g.uniqueId == t_groupId; });
        if(m_impl->groups.size() == before)
            return;
    }
    emit groupsChanged();
}

QVector<PixelParameterData> PixelLayout::groupPixels(const QByteArray &t_groupId) const
{
    QVector<PixelParameterData> results;
    const PixelLayoutGroup g = group(t_groupId);
    for(const auto &run : g.runs)
    {
        PixelSourceLayout *sourceLayout = sourceLayoutFor(run.sourceId);
        if(!sourceLayout)
            continue;
        PixelSource *source = sourceLayout->source();
        const int count = source->pixelCount();
        auto *fixtureSource = dynamic_cast<FixturePixelSource*>(source);
        for(int i = run.first, n = 0; n < run.count(); i += run.step(), ++n)
        {
            if(i < 0 || i >= count)
                continue;
            if(fixtureSource)
            {
                // A fixture's layout slots are its capabilities; a Pixel
                // Graph counts only its colour ones.
                const int colorIndex = fixtureSource->colorIndexOf(i);
                if(colorIndex >= 0)
                    results.append(PixelParameterData(run.sourceId, colorIndex));
            }
            else
                results.append(PixelParameterData(run.sourceId, i));
        }
    }
    return results;
}

QString PixelLayout::name() const
{
    return m_impl->name;
}

void PixelLayout::setName(const QString &t_name)
{
    if(m_impl->name == t_name)
        return;
    m_impl->name = t_name;
    notifyResourceChanged();
}


void PixelLayout::process(ProcessContext &t_context, double t_blend) const
{
    for(auto source : m_impl->sources)
    {
        source->process(t_context, t_blend);
    }
}

void PixelLayout::readFromJson(const QJsonObject &t_json, const LoadContext &t_context)
{
    // Identity is read unconditionally: it used to sit inside the "sources"
    // guard below, so a layout saved with no sources came back nameless and
    // with a freshly generated id.
    if(t_json.contains("name"))
        m_impl->name = t_json.value("name").toString();
    if(t_json.contains("uniqueId"))
        m_impl->uniqueId = t_json.value("uniqueId").toString().toLatin1();
    readResourceJson(t_json);

    if(t_json.contains("sources"))
    {
        m_impl->sources.clear();
        auto sourceArray = t_json.value("sources").toArray();
        for(auto source : sourceArray)
        {
            auto sourceObj = source.toObject();
            auto newLayout = new PixelSourceLayout();
            newLayout->readFromJson(sourceObj, t_context);

            m_impl->sources.append(newLayout);
        }
    }

    QVector<PixelLayoutGroup> groups;
    for(const auto &groupValue : t_json.value("groups").toArray())
    {
        const QJsonObject groupObj = groupValue.toObject();
        PixelLayoutGroup group;
        group.uniqueId = groupObj.value("uniqueId").toString().toLatin1();
        if(group.uniqueId.isEmpty())
            group.uniqueId = QUuid::createUuid().toByteArray();
        group.name = groupObj.value("name").toString();
        for(const auto &runValue : groupObj.value("runs").toArray())
        {
            const QJsonObject runObj = runValue.toObject();
            PixelLayoutRun run;
            run.sourceId = runObj.value("source").toString().toLatin1();
            run.first = runObj.value("first").toInt();
            run.last = runObj.value("last").toInt();
            group.runs.append(run);
        }
        groups.append(group);
    }
    {
        QMutexLocker lock(&m_impl->groupMutex);
        m_impl->groups = groups;
    }
}

void PixelLayout::writeToJson(QJsonObject &t_json) const
{
    QJsonArray sourceArray;
    for(auto source : m_impl->sources)
    {
        QJsonObject sourceObj;
        source->writeToJson(sourceObj);
        sourceArray.append(sourceObj);
    }
    t_json.insert("sources", sourceArray);

    QJsonArray groupArray;
    for(const auto &group : groups())
    {
        QJsonArray runArray;
        for(const auto &run : group.runs)
            runArray.append(QJsonObject{{"source", QString(run.sourceId)}, {"first", run.first}, {"last", run.last}});
        groupArray.append(QJsonObject{{"uniqueId", QString(group.uniqueId)}, {"name", group.name}, {"runs", runArray}});
    }
    t_json.insert("groups", groupArray);
    t_json.insert("name", m_impl->name);
    t_json.insert("uniqueId", QString{m_impl->uniqueId});
    writeResourceJson(t_json);
}

} // namespace photon
