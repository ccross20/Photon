#include <QColor>
#include <QJsonObject>
#include <QTest>
#include "lasertest.h"
#include "data/dmxmatrix.h"
#include "fixture/fixture.h"
#include "fixture/capability/lasercapability.h"
#include "graph/bus/outputoverridesnode.h"
#include "state/laserstates.h"
#include "state/stateevaluationcontext.h"

namespace photon {

namespace {

// 0-based offsets of the FB4's channels within its 39-channel mode.
enum : uint {
    ChMode = 0, ChMasterIntensity = 1, ChTestFrame = 2, ChGeoSizeX = 3,
    ChPage = 13, ChCue = 14, ChCueSpeed = 15, ChDimmer = 16, ChZoom = 17,
    ChRotation = 25, ChPositionX = 27, ChPositionY = 29, ChScanRate = 31, ChStrobe = 38
};

// 0-based offsets of QuickShow's DMX input channels.
enum : uint {
    QsAccess = 0, QsPage = 1, QsCue = 2, QsSpeed = 3, QsFade = 4, QsZoom = 5,
    QsSizeX = 6, QsSizeY = 7, QsAngle = 8, QsPositionX = 9, QsPositionY = 10,
    QsVisible = 11, QsScanRate = 12, QsHue = 14
};

QString quickShowPath()
{
    return QStringLiteral(PHOTON_SOURCE_DIR "/core/resources/fixtures/pangolin-quickshow.json");
}

QString fb4Path()
{
    return QStringLiteral(PHOTON_SOURCE_DIR "/core/resources/fixtures/pangolin-fb4.json");
}

int word(const DMXMatrix &t_matrix, uint t_channel)
{
    return (t_matrix.valueInt(0, t_channel) << 8) | t_matrix.valueInt(0, t_channel + 1);
}

void evaluateState(const StateCapability &t_state, Fixture *t_fixture, DMXMatrix &t_matrix)
{
    StateEvaluationContext context(t_matrix);
    context.fixture = t_fixture;
    t_state.initializeValues(context);
    t_state.evaluate(context);
}

} // namespace

LaserTest::LaserTest(QObject *parent) : QObject{parent}
{
}

void LaserTest::definitionLoads()
{
    Fixture fixture(fb4Path());
    QVERIFY(fixture.isLaser());
    QCOMPARE(fixture.dmxSize(), 39);

    auto *mode = LaserCapability::find(&fixture, LaserCapability::Function_Mode);
    QVERIFY(mode);
    QVERIFY(!mode->is16Bit());

    auto *zoom = LaserCapability::find(&fixture, LaserCapability::Function_Zoom);
    QVERIFY(zoom);
    QVERIFY(zoom->is16Bit());
}

void LaserTest::neutralValues()
{
    Fixture fixture(fb4Path());
    DMXMatrix matrix(1);
    LaserCapability::writeNeutralValues(&fixture, matrix);

    QCOMPARE(word(matrix, ChZoom), 65535);   // sizes are absolute: full
    QCOMPARE(word(matrix, ChPositionX), 32768);
    QCOMPARE(word(matrix, ChRotation), 0);
    QCOMPARE(matrix.valueInt(0, ChCueSpeed), 100);
    QCOMPARE(matrix.valueInt(0, ChScanRate), 255);
    QCOMPARE(matrix.valueInt(0, ChMode), 0);
}

void LaserTest::disarmedIsSafe()
{
    Fixture fixture(fb4Path());
    DMXMatrix matrix(1);
    matrix.setValue(0, ChMode, 251);
    matrix.setValue(0, ChDimmer, 255);
    matrix.setValue(0, ChPage, 3);

    OutputOverridesNode::applyLaserControl(&fixture, matrix);

    QCOMPARE(matrix.valueInt(0, ChMode), 0);
    QCOMPARE(matrix.valueInt(0, ChDimmer), 0);
    QCOMPARE(matrix.valueInt(0, ChPage), 0);
}

void LaserTest::armedAndSetupModes()
{
    Fixture fixture(fb4Path());

    fixture.setLaserArmed(true);
    DMXMatrix armed(1);
    armed.setValue(0, ChDimmer, 200);
    OutputOverridesNode::applyLaserControl(&fixture, armed);
    QCOMPARE(armed.valueInt(0, ChMode), 251);
    QCOMPARE(armed.valueInt(0, ChDimmer), 200);

    Fixture::LaserSetup setup;
    setup.masterIntensity = 0.5;
    setup.testFrame = 7;
    setup.sizeX = 0.5;
    fixture.setLaserSetup(setup);
    fixture.setLaserSetupActive(true);

    DMXMatrix inSetup(1);
    OutputOverridesNode::applyLaserControl(&fixture, inSetup);
    QCOMPARE(inSetup.valueInt(0, ChMode), 240);
    QCOMPARE(inSetup.valueInt(0, ChMasterIntensity), 128);
    QCOMPARE(inSetup.valueInt(0, ChTestFrame), 7);
    QCOMPARE(word(inSetup, ChGeoSizeX), 49152);

    // Setup takes priority over armed, and leaving it drops back to armed.
    fixture.setLaserSetupActive(false);
    DMXMatrix after(1);
    OutputOverridesNode::applyLaserControl(&fixture, after);
    QCOMPARE(after.valueInt(0, ChMode), 251);
}

void LaserTest::rotationWords()
{
    Fixture fixture(fb4Path());
    LaserRotationState rotation;

    DMXMatrix hold(1);
    evaluateState(rotation, &fixture, hold);
    QCOMPARE(word(hold, ChRotation), 32768);

    rotation.setChannelValue(1, -1.0);
    DMXMatrix fullReverse(1);
    evaluateState(rotation, &fixture, fullReverse);
    QCOMPARE(word(fullReverse, ChRotation), 1);

    rotation.setChannelValue(1, 1.0);
    DMXMatrix fullForward(1);
    evaluateState(rotation, &fixture, fullForward);
    QCOMPARE(word(fullForward, ChRotation), 65535);

    rotation.setChannelValue(2, true);
    DMXMatrix cueRotation(1);
    cueRotation.setValue(0, ChRotation, 99);
    evaluateState(rotation, &fixture, cueRotation);
    QCOMPARE(word(cueRotation, ChRotation), 0);
}

void LaserTest::contentAndStrobe()
{
    Fixture fixture(fb4Path());

    LaserContentState content;
    content.setChannelValue(0, 4);
    content.setChannelValue(1, 12);
    content.setChannelValue(2, 1.5);
    DMXMatrix matrix(1);
    evaluateState(content, &fixture, matrix);
    QCOMPARE(matrix.valueInt(0, ChPage), 4);
    QCOMPARE(matrix.valueInt(0, ChCue), 12);
    QCOMPARE(matrix.valueInt(0, ChCueSpeed), 150);

    LaserStrobeState strobe;
    evaluateState(strobe, &fixture, matrix);
    QCOMPARE(matrix.valueInt(0, ChStrobe), 0);
    strobe.setChannelValue(0, 1.0);
    evaluateState(strobe, &fixture, matrix);
    QCOMPARE(matrix.valueInt(0, ChStrobe), 1);
    strobe.setChannelValue(0, 20.0);
    evaluateState(strobe, &fixture, matrix);
    QCOMPARE(matrix.valueInt(0, ChStrobe), 255);
}

void LaserTest::centeredExtremes()
{
    Fixture fixture(fb4Path());
    LaserPositionState position;

    position.setChannelValue(0, QPointF(-1.0, 0.0));
    DMXMatrix left(1);
    evaluateState(position, &fixture, left);
    QCOMPARE(word(left, ChPositionX), 0);

    position.setChannelValue(0, QPointF(1.0, 0.0));
    DMXMatrix right(1);
    evaluateState(position, &fixture, right);
    QCOMPARE(word(right, ChPositionX), 65535);
    QCOMPARE(word(right, ChPositionY), 32768);   // y = 0 -> centred

    position.setChannelValue(0, QPointF(0.0, -1.0));
    DMXMatrix down(1);
    evaluateState(position, &fixture, down);
    QCOMPARE(word(down, ChPositionX), 32768);
    QCOMPARE(word(down, ChPositionY), 0);
}

void LaserTest::positionPointSaves()
{
    LaserPositionState position;
    position.setChannelValue(0, QPointF(0.25, -0.5));
    QJsonObject json;
    position.writeToJson(json);

    LaserPositionState loaded;
    LoadContext context{nullptr};
    loaded.readFromJson(json, context);
    QCOMPARE(loaded.getChannelValue(0).toPointF(), QPointF(0.25, -0.5));
}

// The QuickShow DMX input profile: 16 single-byte channels, a laser with no
// setup profile, and neutral values matching QuickShow's chart defaults.
void LaserTest::quickShowProfile()
{
    Fixture fixture(quickShowPath());
    QVERIFY(fixture.isLaser());
    QCOMPARE(fixture.dmxSize(), 16);
    QVERIFY(!LaserCapability::find(&fixture, LaserCapability::Function_SetupSizeX));

    auto *cue = LaserCapability::find(&fixture, LaserCapability::Function_QuickShowCue);
    QVERIFY(cue);
    QVERIFY(!cue->is16Bit());

    DMXMatrix matrix(1);
    LaserCapability::writeNeutralValues(&fixture, matrix);
    QCOMPARE(matrix.valueInt(0, QsCue), 0);          // no cue
    QCOMPARE(matrix.valueInt(0, QsZoom), 127);       // cue's own size
    QCOMPARE(matrix.valueInt(0, QsSizeX), 255);      // full
    QCOMPARE(matrix.valueInt(0, QsVisible), 255);    // all points
    QCOMPARE(matrix.valueInt(0, QsHue), 0);          // cue's own colour

    // Content and size states write QuickShow's encodings.
    LaserContentState content;
    content.setChannelValue(0, 3);     // page 3
    content.setChannelValue(1, 5);     // cue 5
    content.setChannelValue(2, 1.0);   // normal speed
    LaserSizeState size;
    evaluateState(content, &fixture, matrix);
    evaluateState(size, &fixture, matrix);
    QCOMPARE(LaserCapability::quickShowPageFromRaw(matrix.valueInt(0, QsPage)), 3);
    QCOMPARE(LaserCapability::quickShowCueFromRaw(matrix.valueInt(0, QsCue)), 5);
    QCOMPARE(matrix.valueInt(0, QsSpeed), 127);
    QCOMPARE(matrix.valueInt(0, QsZoom), 127);       // zoom 1 = cue's own size
    QCOMPARE(matrix.valueInt(0, QsSizeX), 255);
}

// Access follows arming (255 armed, 0 not); disarmed also clears the cue,
// since on QuickShow page 0 is page 1 rather than "no output".
void LaserTest::quickShowArming()
{
    Fixture fixture(quickShowPath());
    DMXMatrix matrix(1);
    matrix.setValue(0, QsCue, 60);
    matrix.setValue(0, QsFade, 255);

    OutputOverridesNode::applyLaserControl(&fixture, matrix);
    QCOMPARE(matrix.valueInt(0, QsAccess), 0);
    QCOMPARE(matrix.valueInt(0, QsCue), 0);
    QCOMPARE(matrix.valueInt(0, QsFade), 0);

    fixture.setLaserArmed(true);
    matrix.setValue(0, QsCue, 60);
    OutputOverridesNode::applyLaserControl(&fixture, matrix);
    QCOMPARE(matrix.valueInt(0, QsAccess), 255);
    QCOMPARE(matrix.valueInt(0, QsCue), 60);
}

void LaserTest::quickShowEncodings()
{
    for(int page = 1; page <= 9; ++page)
        QCOMPARE(LaserCapability::quickShowPageFromRaw(LaserCapability::quickShowPageRaw(page)), page);
    for(int cue = 1; cue <= 48; ++cue)
        QCOMPARE(LaserCapability::quickShowCueFromRaw(LaserCapability::quickShowCueRaw(cue)), cue);
    QCOMPARE(LaserCapability::quickShowCueRaw(0), 0);
    QCOMPARE(LaserCapability::quickShowCueRaw(1), 33);

    QCOMPARE(LaserCapability::quickShowSpeedRaw(0.0), 17);
    QCOMPARE(LaserCapability::quickShowSpeedRaw(0.5), 64);
    QCOMPARE(LaserCapability::quickShowSpeedRaw(2.0), 254);
    QCOMPARE(LaserCapability::quickShowScanRateRaw(1.0), 0);      // cue's own
    QCOMPARE(LaserCapability::quickShowScanRateRaw(0.5), 64);

    QCOMPARE(LaserCapability::quickShowHueRaw(QColor(Qt::red), 0.0), 0);     // mix off: cue colour
    QCOMPARE(LaserCapability::quickShowHueRaw(QColor(Qt::white), 1.0), 240);  // white
    const int blue = LaserCapability::quickShowHueRaw(QColor(Qt::blue), 1.0);
    QVERIFY(blue >= 32 && blue <= 224);
}

} // namespace photon
