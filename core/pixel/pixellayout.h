#ifndef PHOTON_PIXELLAYOUT_H
#define PHOTON_PIXELLAYOUT_H
#include <cstdlib>
#include "photon-global.h"
#include "pixel/canvas.h"
#include "project/projectresource.h"

namespace photon {

struct PixelParameterData;

// A run of one source's pixels, first to last inclusive - last < first runs
// backwards. sourceId is the source's sourceUniqueId() (a strip's or a
// fixture's id).
struct PixelLayoutRun
{
    QByteArray sourceId;
    int first = 0;
    int last = 0;

    int count() const { return std::abs(last - first) + 1; }
    int step() const { return last < first ? -1 : 1; }
    bool operator==(const PixelLayoutRun &o) const
    { return sourceId == o.sourceId && first == o.first && last == o.last; }
};

// A named, ordered run of pixels that can span sources - e.g. one strip's
// pixels then another's, backwards. Arranging a group follows its order, and
// a Pixels from Layout Group node hands its pixels to a Pixel Graph in it.
struct PixelLayoutGroup
{
    QByteArray uniqueId;
    QString name;
    QVector<PixelLayoutRun> runs;

    int pixelCount() const
    {
        int n = 0;
        for(const auto &run : runs)
            n += run.count();
        return n;
    }
    bool operator==(const PixelLayoutGroup &o) const
    { return uniqueId == o.uniqueId && name == o.name && runs == o.runs; }
};

class PHOTONCORE_EXPORT PixelLayout : public QObject, public ProjectResource
{
    Q_OBJECT
public:

    PixelLayout();
    virtual ~PixelLayout();

    QByteArray uniqueId() const;


    QString name() const;
    void setName(const QString &);

    // ProjectResource
    QByteArray resourceId() const override{return uniqueId();}
    QByteArray resourceTypeId() const override{return "pixel-layout";}
    QString resourceName() const override{return name();}
    void setResourceName(const QString &t_name) override{setName(t_name);}
    QObject *resourceObject() override{return this;}
    QWidget *createResourceEditor() override;

    void addSource(PixelSourceLayout *);
    void removeSource(PixelSourceLayout *);

    const QVector<PixelSourceLayout*> &sourceLayouts() const;

    QVector<PixelSource*> sources() const;
    // The source layout whose source has this sourceUniqueId(), or null.
    PixelSourceLayout *sourceLayoutFor(const QByteArray &sourceId) const;

    // Groups. Safe to read from any thread (the eval thread reads them for
    // Pixels from Layout Group); edited on the main thread.
    QVector<PixelLayoutGroup> groups() const;
    PixelLayoutGroup group(const QByteArray &groupId) const;
    void setGroups(const QVector<PixelLayoutGroup> &);
    void addGroup(const PixelLayoutGroup &);
    void updateGroup(const PixelLayoutGroup &);
    void removeGroup(const QByteArray &groupId);

    // A group's pixels in its order, as a Pixel Graph addresses them. A run
    // past the end of its source is cut short; a source not in the layout is
    // skipped. Safe from any thread.
    QVector<PixelParameterData> groupPixels(const QByteArray &groupId) const;

    virtual void process(ProcessContext &, double blend=1.0) const;

    virtual void readFromJson(const QJsonObject &, const LoadContext &);
    virtual void writeToJson(QJsonObject &) const;

signals:
    void sourceWillBeAdded(photon::PixelSourceLayout *, int);
    void sourceWasAdded(photon::PixelSourceLayout *, int);
    void sourceWillBeRemoved(photon::PixelSourceLayout *, int);
    void sourceWasRemoved(photon::PixelSourceLayout *, int);
    void layoutModified();
    void groupsChanged();

private:
    class Impl;
    Impl *m_impl;
};

} // namespace photon

#endif // PHOTON_PIXELLAYOUT_H
