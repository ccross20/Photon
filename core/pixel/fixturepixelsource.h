#ifndef FIXTUREPIXELSOURCE_H
#define FIXTUREPIXELSOURCE_H
#include "pixelsource.h"


namespace photon {

class PHOTONCORE_EXPORT FixturePixelSource : public PixelSource
{
public:
    FixturePixelSource(const QVector<FixtureCapability *> &);
    virtual ~FixturePixelSource();

    const QVector<FixtureCapability *> &capabilities() const;
    Fixture *fixture() const;
    virtual int dmxOffset() const override;
    virtual int dmxSize() const override;
    virtual int universe() const override;
    int lastUniverse() const override;
    // Which colour capability slot t_index is (the index Fixture::colorAtIndex
    // takes), or -1 if that slot isn't a colour.
    int colorIndexOf(int t_index) const;

    int pixelCount() const override;

    virtual void process(ProcessContext &, const QVector<QPointF> &positions, double blend = 1.0) const override;
    void collectSampleUVs(QVector<QPointF> &out, const QVector<QPointF> &positions) const override;

    virtual void readFromJson(const QJsonObject &, const LoadContext &) override;
    virtual void writeToJson(QJsonObject &) const override;

    QByteArray sourceUniqueId() const override;


private:
    class Impl;
    Impl *m_impl;
};

} // namespace photon

#endif // FIXTUREPIXELSOURCE_H
