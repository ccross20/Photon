#ifndef PHOTON_PIXELSTRIPTEST_H
#define PHOTON_PIXELSTRIPTEST_H

#include <QObject>

namespace photon {

class PixelStripTest : public QObject
{
    Q_OBJECT

private slots:
    void addressesRunOnIntoNextUniverse();
    void offsetStartsPartWayThroughAUniverse();
    void lastUniverse();
    void processWritesPastTheFirstUniverse();
    void projectCountsUniversesStripsRunInto();
    void setPixelColorWritesAtItsAddress();
    void pixelsFromStripsListsEachStripsPixels();
};

} // namespace photon

#endif // PHOTON_PIXELSTRIPTEST_H
