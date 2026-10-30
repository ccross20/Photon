#include <QSettings>
#include "applicationsettings.h"

namespace photon {

namespace {
    const char *kGroup = "Settings";
    const char *kSongDataLibraryPath = "songDataLibraryPath";
    const char *kSongAnalysisToolPath = "songAnalysisToolPath";
}

QString ApplicationSettings::songDataLibraryPath()
{
    QSettings settings;
    settings.beginGroup(kGroup);
    QString value = settings.value(kSongDataLibraryPath).toString();
    settings.endGroup();
    return value;
}

void ApplicationSettings::setSongDataLibraryPath(const QString &t_path)
{
    QSettings settings;
    settings.beginGroup(kGroup);
    settings.setValue(kSongDataLibraryPath, t_path);
    settings.endGroup();
}

QString ApplicationSettings::songAnalysisToolPath()
{
    QSettings settings;
    settings.beginGroup(kGroup);
    QString value = settings.value(kSongAnalysisToolPath).toString();
    settings.endGroup();
#ifdef PHOTON_SONG_ANALYSIS_DIR
    if(value.isEmpty())
        value = QStringLiteral(PHOTON_SONG_ANALYSIS_DIR);
#endif
    return value;
}

void ApplicationSettings::setSongAnalysisToolPath(const QString &t_path)
{
    QSettings settings;
    settings.beginGroup(kGroup);
    if(t_path.isEmpty())
        settings.remove(kSongAnalysisToolPath);
    else
        settings.setValue(kSongAnalysisToolPath, t_path);
    settings.endGroup();
}

} // namespace photon
