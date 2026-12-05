#include <QTest>
#include "bustest.h"
#include "graph/bus/busgraph.h"
#include "graph/bus/dmxgeneratematrixnode.h"
#include "graph/bus/dmxwriternode.h"
#include "data/dmxmatrix.h"

namespace photon {

BusTest::BusTest(QObject *parent)
    : QObject{parent}
{

}

void BusTest::readDMX()
{
    DMXGenerateMatrixNode *generateNode = new DMXGenerateMatrixNode;
    generateNode->createParameters();


    DMXWriterNode *writerNode = new DMXWriterNode;
    writerNode->createParameters();

    BusGraph *bus = new BusGraph;

    bus->addNode(generateNode);
    bus->addNode(writerNode);

    bus->connectParameters(generateNode->findParameter(DMXGenerateMatrixNode::OutputDMX), writerNode->findParameter(DMXWriterNode::InputDMX));

    keira::EvaluationContext context;
    QBENCHMARK
    {
        generateNode->markDirty(keira::Dirty_Eval);
        bus->evaluate(&context);
        bus->markClean();
    }

    delete bus;
}

// The sACN node's "Universes" setting: ranges and single universes, in any
// order, with spaces and repeats.
void BusTest::parsesUniverseSelections()
{
    bool ok = false;
    QCOMPARE(DMXMatrix::parseUniverses("1-4, 11-13", &ok), (QVector<int>{1, 2, 3, 4, 11, 12, 13}));
    QVERIFY(ok);
    QCOMPARE(DMXMatrix::parseUniverses(" 30 ,2-3,3 ", &ok), (QVector<int>{2, 3, 30}));
    QVERIFY(ok);
    QCOMPARE(DMXMatrix::parseUniverses("", &ok), QVector<int>{});
    QVERIFY(ok);
}

void BusTest::rejectsBadUniverseSelections()
{
    for(const QString &text : {QString("1-"), QString("4-1"), QString("0"), QString("a"),
                               QString("1-2-3"), QString("64000")})
    {
        bool ok = true;
        QVERIFY2(DMXMatrix::parseUniverses(text, &ok).isEmpty(), qPrintable(text));
        QVERIFY2(!ok, qPrintable(text));
    }
}

} // namespace photon
