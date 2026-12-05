#include <QJsonObject>
#include <QTest>
#include "pixellayouttest.h"
#include "pixel/pixellayout.h"
#include "pixel/pixellayoutedit.h"
#include "pixel/pixelsourcelayout.h"
#include "pixel/pixelstrip.h"
#include "graph/parameter/pixellistparameter.h"
#include "project/project.h"

namespace photon {

using namespace PixelLayoutEdit;

namespace {

// A project with two strips, "Left" (10 px) and "Right" (6 px), in a layout.
struct Fixture2
{
    Project project;
    PixelLayout layout;
    PixelStrip *left;
    PixelStrip *right;
    PixelSourceLayout *leftLayout;
    PixelSourceLayout *rightLayout;

    Fixture2()
    {
        left = new PixelStrip;
        left->setName("Left");
        left->setPixelCount(10);
        left->setParentSceneObject(project.sceneRoot());
        right = new PixelStrip;
        right->setName("Right");
        right->setPixelCount(6);
        right->setParentSceneObject(project.sceneRoot());
        leftLayout = new PixelSourceLayout(left);
        rightLayout = new PixelSourceLayout(right);
        layout.addSource(leftLayout);
        layout.addSource(rightLayout);
    }
};

} // namespace

void PixelLayoutTest::groupsRoundTripThroughJson()
{
    Fixture2 f;
    PixelLayoutGroup group;
    group.name = "Wall";
    group.runs = {{f.left->uniqueId(), 0, 9}, {f.right->uniqueId(), 5, 0}};
    f.layout.addGroup(group);

    QJsonObject json;
    f.layout.writeToJson(json);
    PixelLayout loaded;
    LoadContext context{&f.project};
    loaded.readFromJson(json, context);

    QCOMPARE(loaded.groups().size(), 1);
    QCOMPARE(loaded.groups()[0].name, QString("Wall"));
    QCOMPARE(loaded.groups()[0].runs, group.runs);
    QCOMPARE(loaded.groups()[0].uniqueId, f.layout.groups()[0].uniqueId);
}

// A run backwards and on into another strip, cut short at a strip's end -
// the order a Pixel Graph gets them in.
void PixelLayoutTest::groupPixelsFollowRunsAcrossStrips()
{
    Fixture2 f;
    PixelLayoutGroup group;
    group.runs = {{f.left->uniqueId(), 2, 0}, {f.right->uniqueId(), 4, 8}};
    f.layout.addGroup(group);
    const QByteArray id = f.layout.groups()[0].uniqueId;

    const auto pixels = f.layout.groupPixels(id);
    QCOMPARE(pixels.size(), 5);   // 2,1,0 then 4,5 (Right has no 6-8)
    QCOMPARE(pixels[0].fixtureId, f.left->uniqueId());
    QCOMPARE(pixels[0].index, 2);
    QCOMPARE(pixels[2].index, 0);
    QCOMPARE(pixels[3].fixtureId, f.right->uniqueId());
    QCOMPARE(pixels[4].index, 5);

    const auto refs = PixelLayoutEdit::groupPixels(&f.layout, f.layout.groups()[0]);
    QCOMPARE(refs.size(), 5);
    QCOMPARE(refs[3].layout, f.rightLayout);
}

void PixelLayoutTest::toRunsMergesConsecutivePixels()
{
    Fixture2 f;
    QVector<PixelRef> pixels = runBetween({f.leftLayout, 0}, {f.leftLayout, 4});
    pixels += runBetween({f.rightLayout, 3}, {f.rightLayout, 0});
    pixels.append({f.leftLayout, 7});
    const auto runs = toRuns(pixels);
    QCOMPARE(runs.size(), 3);
    QCOMPARE(runs[0], (PixelLayoutRun{f.left->uniqueId(), 0, 4}));
    QCOMPARE(runs[1], (PixelLayoutRun{f.right->uniqueId(), 3, 0}));
    QCOMPARE(runs[2], (PixelLayoutRun{f.left->uniqueId(), 7, 7}));
}

void PixelLayoutTest::describeAndParseRoundTrip()
{
    Fixture2 f;
    QVector<PixelRef> pixels = runBetween({f.leftLayout, 0}, {f.leftLayout, 4});
    pixels.append({f.leftLayout, 8});
    pixels += runBetween({f.rightLayout, 5}, {f.rightLayout, 2});
    const QString text = describe(pixels);
    QCOMPARE(text, QString("Left 0-4, 8, Right 5-2"));

    bool ok = false;
    QCOMPARE(parse(text, &f.layout, &ok), pixels);
    QVERIFY(ok);
    // Names any case, spaces loose.
    QCOMPARE(parse("left 0 - 4,8 ,  RIGHT 5-2", &f.layout, &ok), pixels);
    QVERIFY(ok);
}

void PixelLayoutTest::parseRejectsBadText()
{
    Fixture2 f;
    bool ok = true;
    QString error;
    QVERIFY(parse("0-4", &f.layout, &ok, &error).isEmpty());   // no source named
    QVERIFY(!ok);
    QVERIFY(!error.isEmpty());
    parse("Left 0-20", &f.layout, &ok, &error);                // past the end
    QVERIFY(!ok);
    QVERIFY(error.contains("0-9"));
    parse("Left abc", &f.layout, &ok);
    QVERIFY(!ok);
    QVERIFY(parse("", &f.layout, &ok).isEmpty());
    QVERIFY(ok);
}

void PixelLayoutTest::gridSerpentineReversesEveryOtherRow()
{
    const QRectF rect(0, 0, 1, 1);
    const auto points = grid(6, rect, 3, true, false);
    // Row 0 left to right, row 1 right to left.
    QCOMPARE(points[0], QPointF(0, 0));
    QCOMPARE(points[2], QPointF(1, 0));
    QCOMPARE(points[3], QPointF(1, 1));
    QCOMPARE(points[5], QPointF(0, 1));

    const auto columns = grid(4, rect, 2, false, true);   // columns first
    QCOMPARE(columns[1], QPointF(0, 1));
    QCOMPARE(columns[2], QPointF(1, 0));
}

void PixelLayoutTest::lineAndArcHitTheirEnds()
{
    const auto l = line(5, QPointF(0.1, 0.5), QPointF(0.9, 0.5));
    QCOMPARE(l.first(), QPointF(0.1, 0.5));
    QCOMPARE(l.last(), QPointF(0.9, 0.5));
    QCOMPARE(l[2], QPointF(0.5, 0.5));

    // Half circle from the left, over the top, to the right.
    const auto a = arc(3, QPointF(0.5, 0.5), 0.25, 180, 180, false);
    QVERIFY(qFuzzyCompare(a[0].x(), 0.25));
    QVERIFY(qFuzzyCompare(a[1].y(), 0.25));
    QVERIFY(qFuzzyCompare(a[2].x(), 0.75));

    // A closed circle doesn't repeat its start.
    const auto c = arc(4, QPointF(0, 0), 1, 0, 360, true);
    QVERIFY(std::abs(c[3].y() - (-1.0)) < 1e-9);   // 270 degrees: up
}

void PixelLayoutTest::distributeSpacesEvenly()
{
    const QVector<QPointF> bunched = {QPointF(0, 0), QPointF(0.1, 0), QPointF(0.2, 0), QPointF(1, 0)};
    const auto even = distribute(bunched);
    QVERIFY(std::abs(even[1].x() - 1.0 / 3) < 1e-9);
    QVERIFY(std::abs(even[2].x() - 2.0 / 3) < 1e-9);
    QCOMPARE(even.last(), QPointF(1, 0));
}

void PixelLayoutTest::setPixelPositionsClampsToCanvas()
{
    PixelStrip strip;
    strip.setPixelCount(3);
    PixelSourceLayout sourceLayout(&strip);
    int emitted = 0;
    QObject::connect(&sourceLayout, &PixelSourceLayout::pixelPositionsChanged, [&emitted]() { ++emitted; });
    sourceLayout.setPixelPositions({{0, QPointF(-1, 0.5)}, {2, QPointF(0.5, 2)}, {9, QPointF(0.5, 0.5)}});
    QCOMPARE(sourceLayout.pixelPosition(0), QPointF(0, 0.5));
    QCOMPARE(sourceLayout.pixelPosition(2), QPointF(0.5, 1));
    QCOMPARE(emitted, 1);
}

} // namespace photon
