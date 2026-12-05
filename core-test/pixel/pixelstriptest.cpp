#include <QTest>
#include "pixelstriptest.h"
#include "pixel/pixelstrip.h"
#include "processcontext.h"
#include "project/project.h"
#include "scene/scenemanager.h"
#include "graph/node/pixel/pixelsfromstripsnode.h"

namespace photon {

namespace {

QPair<int, int> address(const PixelStrip &strip, int index)
{
    int universe = 0;
    int channel = 0;
    strip.pixelAddress(index, &universe, &channel);
    return {universe, channel};
}

} // namespace

// 170 RGB pixels fill a universe (510 channels); the 171st starts the next
// one at channel 0, as pixel controllers expect.
void PixelStripTest::addressesRunOnIntoNextUniverse()
{
    PixelStrip strip;
    strip.setUniverse(3);
    strip.setPixelCount(400);

    QCOMPARE(address(strip, 0), qMakePair(3, 0));
    QCOMPARE(address(strip, 169), qMakePair(3, 507));
    QCOMPARE(address(strip, 170), qMakePair(4, 0));
    QCOMPARE(address(strip, 339), qMakePair(4, 507));
    QCOMPARE(address(strip, 340), qMakePair(5, 0));
}

// A strip starting at channel 500 fits four pixels (500-511) before it moves
// on; a pixel is never split across two universes.
void PixelStripTest::offsetStartsPartWayThroughAUniverse()
{
    PixelStrip strip;
    strip.setDMXOffset(500);
    strip.setPixelCount(10);

    QCOMPARE(address(strip, 3), qMakePair(1, 509));
    QCOMPARE(address(strip, 4), qMakePair(2, 0));
    QCOMPARE(address(strip, 5), qMakePair(2, 3));
}

void PixelStripTest::lastUniverse()
{
    PixelStrip strip;
    strip.setPixelCount(170);
    QCOMPARE(strip.lastUniverse(), 1);
    strip.setPixelCount(171);
    QCOMPARE(strip.lastUniverse(), 2);
    strip.setPixelCount(1000);       // 5 x 170 = 850, then 150 more
    QCOMPARE(strip.lastUniverse(), 6);
    QCOMPARE(strip.dmxSize(), 3000);
}

void PixelStripTest::processWritesPastTheFirstUniverse()
{
    PixelStrip strip;
    strip.setPixelCount(172);

    QVector<QColor> colors(172, QColor(0, 0, 0));
    colors[169] = QColor(10, 20, 30);
    colors[170] = QColor(40, 50, 60);
    colors[171] = QColor(70, 80, 90);
    const QVector<QPointF> positions(172);

    DMXMatrix matrix(2);
    ProcessContext context(matrix);
    context.gatheredColors = &colors;
    strip.process(context, positions);

    QCOMPARE(int(matrix.value(0, 507)), 10);
    QCOMPARE(int(matrix.value(0, 509)), 30);
    QCOMPARE(int(matrix.value(0, 510)), 0);    // left unused, not part of a pixel
    QCOMPARE(int(matrix.value(1, 0)), 40);
    QCOMPARE(int(matrix.value(1, 2)), 60);
    QCOMPARE(int(matrix.value(1, 3)), 70);
    QCOMPARE(int(matrix.value(1, 5)), 90);
}

void PixelStripTest::projectCountsUniversesStripsRunInto()
{
    Project project;
    QCOMPARE(project.universeCount(), 1);

    auto *strip = new PixelStrip;
    strip->setParentSceneObject(project.sceneRoot());
    strip->setUniverse(4);
    strip->setPixelCount(100);
    QCOMPARE(project.universeCount(), 4);

    strip->setPixelCount(400);       // 170 + 170 + 60: runs on to universe 6
    QCOMPARE(project.universeCount(), 6);
}

// Set Pixel Color in a Pixel Graph writes a strip's pixel through this.
void PixelStripTest::setPixelColorWritesAtItsAddress()
{
    PixelStrip strip;
    strip.setUniverse(2);
    strip.setPixelCount(200);
    DMXMatrix matrix(4);

    strip.setPixelColor(171, QColor(10, 20, 30), matrix);   // universe 3, channel 3
    QCOMPARE(int(matrix.channels[2][3]), 10);
    QCOMPARE(int(matrix.channels[2][4]), 20);
    QCOMPARE(int(matrix.channels[2][5]), 30);

    strip.setPixelColor(200, Qt::white, matrix);   // past the end: ignored
    strip.setPixelColor(-1, Qt::white, matrix);
    QCOMPARE(int(matrix.channels[2][6]), 0);
    QCOMPARE(int(matrix.channels[1][0]), 0);
}

void PixelStripTest::pixelsFromStripsListsEachStripsPixels()
{
    Project project;
    auto *a = new PixelStrip;
    a->setParentSceneObject(project.sceneRoot());
    a->setPixelCount(3);
    a->setTags({"Ceiling"});
    auto *b = new PixelStrip;
    b->setParentSceneObject(project.sceneRoot());
    b->setPixelCount(2);

    auto all = PixelsFromStripsNode::collect(&project, {}, {});
    QCOMPARE(all.size(), 5);
    QCOMPARE(all[0].fixtureId, a->uniqueId());
    QCOMPARE(all[2].index, 2);
    QCOMPARE(all[3].fixtureId, b->uniqueId());
    QCOMPARE(all[3].index, 0);

    auto justB = PixelsFromStripsNode::collect(&project, b->uniqueId(), {});
    QCOMPARE(justB.size(), 2);
    QCOMPARE(justB[1].fixtureId, b->uniqueId());

    auto tagged = PixelsFromStripsNode::collect(&project, {}, {"ceiling"});
    QCOMPARE(tagged.size(), 3);
    QCOMPARE(tagged[0].fixtureId, a->uniqueId());

    // The Pixel Graph finds a strip from its pixels' id this way.
    QCOMPARE(dynamic_cast<PixelSource*>(project.scene()->findObjectById(b->uniqueId())),
             static_cast<PixelSource*>(b));
}

} // namespace photon
