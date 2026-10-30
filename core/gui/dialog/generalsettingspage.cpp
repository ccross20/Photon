#include <QLineEdit>
#include <QPushButton>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QFileDialog>
#include "generalsettingspage.h"
#include "settings/applicationsettings.h"
#include "photoncore.h"
#include "library/songlibrary.h"

namespace photon {

GeneralSettingsPage::GeneralSettingsPage(QWidget *t_parent)
    : AppSettingsPage("General", t_parent)
{
    m_songDataLibraryPathEdit = new QLineEdit;
    m_songDataLibraryPathEdit->setText(ApplicationSettings::songDataLibraryPath());
    connect(m_songDataLibraryPathEdit, &QLineEdit::editingFinished, this, &GeneralSettingsPage::songDataLibraryPathEdited);

    auto *browseButton = new QPushButton("Browse...");
    connect(browseButton, &QPushButton::clicked, this, &GeneralSettingsPage::browseSongDataLibraryPath);

    auto *pathRow = new QHBoxLayout;
    pathRow->addWidget(m_songDataLibraryPathEdit);
    pathRow->addWidget(browseButton);

    m_songAnalysisToolPathEdit = new QLineEdit;
    m_songAnalysisToolPathEdit->setText(ApplicationSettings::songAnalysisToolPath());
    m_songAnalysisToolPathEdit->setToolTip("Folder containing analyze.py and its .venv (tools/song-analysis)");
    connect(m_songAnalysisToolPathEdit, &QLineEdit::editingFinished, this, &GeneralSettingsPage::songAnalysisToolPathEdited);

    auto *toolBrowseButton = new QPushButton("Browse...");
    connect(toolBrowseButton, &QPushButton::clicked, this, &GeneralSettingsPage::browseSongAnalysisToolPath);

    auto *toolRow = new QHBoxLayout;
    toolRow->addWidget(m_songAnalysisToolPathEdit);
    toolRow->addWidget(toolBrowseButton);

    auto *form = new QFormLayout;
    form->addRow("Song Data Library", pathRow);
    form->addRow("Song Analysis Tool", toolRow);

    setLayout(form);
}

void GeneralSettingsPage::songDataLibraryPathEdited()
{
    const QString path = m_songDataLibraryPathEdit->text();
    ApplicationSettings::setSongDataLibraryPath(path);

    if(path.isEmpty())
        photonApp->songLibrary()->close();
    else
        photonApp->songLibrary()->open(path);
}

void GeneralSettingsPage::browseSongDataLibraryPath()
{
    const QString path = QFileDialog::getExistingDirectory(this, "Song Data Library",
                                                             m_songDataLibraryPathEdit->text());
    if(path.isEmpty())
        return;

    m_songDataLibraryPathEdit->setText(path);
    ApplicationSettings::setSongDataLibraryPath(path);
    photonApp->songLibrary()->open(path);
}

void GeneralSettingsPage::songAnalysisToolPathEdited()
{
    ApplicationSettings::setSongAnalysisToolPath(m_songAnalysisToolPathEdit->text());
    // Cleared: show the default it falls back to.
    if(m_songAnalysisToolPathEdit->text().isEmpty())
        m_songAnalysisToolPathEdit->setText(ApplicationSettings::songAnalysisToolPath());
}

void GeneralSettingsPage::browseSongAnalysisToolPath()
{
    const QString path = QFileDialog::getExistingDirectory(this, "Song Analysis Tool",
                                                             m_songAnalysisToolPathEdit->text());
    if(path.isEmpty())
        return;

    m_songAnalysisToolPathEdit->setText(path);
    ApplicationSettings::setSongAnalysisToolPath(path);
}

} // namespace photon
