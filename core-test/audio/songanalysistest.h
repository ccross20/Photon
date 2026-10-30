#ifndef PHOTON_SONGANALYSISTEST_H
#define PHOTON_SONGANALYSISTEST_H

#include <QObject>

namespace photon {

// Song notation: SongData's sections/events surviving the v2 sidecar format
// (and v1 files still loading), and SongAnalysisImport reading the analysis
// tool's JSON.
class SongAnalysisTest : public QObject
{
    Q_OBJECT
public:
    explicit SongAnalysisTest(QObject *parent = nullptr);

private slots:
    void notationRoundTrip();
    void readsVersion1();
    void importsAnalysis();
    void keepsExistingBeatsAndStems();
    void rejectsOtherJson();
    void exportRoundTrip();
    void mergesStemChanges();
    void stemPlayerMixesStems();
    void stemPlayerDecodesSongFiles();
};

} // namespace photon

#endif // PHOTON_SONGANALYSISTEST_H
