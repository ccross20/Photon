#ifndef PHOTON_PIXELLAYOUTTEST_H
#define PHOTON_PIXELLAYOUTTEST_H

#include <QObject>

namespace photon {

class PixelLayoutTest : public QObject
{
    Q_OBJECT

private slots:
    void groupsRoundTripThroughJson();
    void groupPixelsFollowRunsAcrossStrips();
    void toRunsMergesConsecutivePixels();
    void describeAndParseRoundTrip();
    void parseRejectsBadText();
    void gridSerpentineReversesEveryOtherRow();
    void lineAndArcHitTheirEnds();
    void distributeSpacesEvenly();
    void setPixelPositionsClampsToCanvas();
};

} // namespace photon

#endif // PHOTON_PIXELLAYOUTTEST_H
