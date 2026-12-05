#ifndef PHOTON_BUSEVALUATOR_H
#define PHOTON_BUSEVALUATOR_H

#include <QObject>
#include "busgraph.h"

namespace keira { class GraphEvaluator; }

namespace photon {

class PHOTONCORE_EXPORT BusEvaluator : public QObject
{
    Q_OBJECT
public:
    explicit BusEvaluator(QObject *parent = nullptr);
    ~BusEvaluator();

    void setBus(BusGraph *);
    BusGraph *bus();

    DMXMatrix dmxMatrix() const;
    // The frame as it was before laser arming was applied, so the
    // visualizer can preview lasers that are disarmed in the real rig.
    DMXMatrix laserPreviewMatrix() const;

    keira::GraphEvaluator *graphEvaluator() const;

    // How many universes each frame's DMX matrix holds - the project's
    // highest universe in use (see Project::universeCount()), at least 2 and
    // at most DMXMatrix::MaxUniverses. Safe to call from any thread.
    void setUniverseCount(int count);
    int universeCount() const;

public slots:
    void setBpm(double bpm);
    void tap();

signals:
    void evaluationCompleted();

private slots:
    void onFrameComplete();

private:
    class Impl;
    Impl *m_impl;
};

} // namespace photon

#endif // PHOTON_BUSEVALUATOR_H
