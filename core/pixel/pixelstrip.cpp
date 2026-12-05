#include <QVBoxLayout>
#include <QLineEdit>
#include <QTextEdit>
#include <QComboBox>
#include <QLabel>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QSignalBlocker>
#include "pixelstrip.h"
#include "vector3edit.h"
#include "propertywidgets.h"
#include "tag/tageditorwidget.h"
#include "photoncore.h"
#include "project/project.h"

namespace photon {

class PixelStripEditorWidget::Impl
{
public:
    Impl();
    PixelStrip *pixelStrip = nullptr;
    PropertyForm *form;
    QLineEdit *nameEdit;
    TagEditorWidget *tagEditor;
    QSpinBox *pixelCountSpin;
    QSpinBox *universeSpin;
    QSpinBox *offsetSpin;
    QLabel *endLabel;
    QDoubleSpinBox *centerSpin;
    QDoubleSpinBox *rotationSpin;
    QDoubleSpinBox *bendSpin;
    QDoubleSpinBox *lengthSpin;
    Vector3Edit *positionEdit;
    Vector3Edit *rotationEdit;
};

PixelStripEditorWidget::Impl::Impl(){

    form = new PropertyForm;

    form->addSection("General");

    nameEdit = new QLineEdit;
    form->addRow("Name", nameEdit);

    tagEditor = new TagEditorWidget(
        [this](){ return pixelStrip ? pixelStrip->tags() : QStringList(); },
        [this](const QStringList &tags){ if(pixelStrip) pixelStrip->setTags(tags); },
        [](){ return photonApp->project() ? photonApp->project()->allTags() : QStringList(); });
    form->addRow("Tags", tagEditor);

    pixelCountSpin = new QSpinBox;
    pixelCountSpin->setMinimum(1);
    pixelCountSpin->setMaximum(10000);
    form->addRow("Pixel Count", pixelCountSpin);

    universeSpin = new QSpinBox;
    universeSpin->setMinimum(1);
    universeSpin->setMaximum(512);
    form->addRow("Universe", universeSpin);

    offsetSpin = new QSpinBox;
    offsetSpin->setMinimum(0);
    offsetSpin->setMaximum(511);
    form->addRow("DMX Offset", offsetSpin);

    // Where the last pixel lands, once the strip has run on through as many
    // universes as it needs (170 RGB pixels to a universe).
    endLabel = new QLabel;
    form->addRow("Ends At", endLabel);

    centerSpin = new QDoubleSpinBox;
    centerSpin->setMinimum(0);
    centerSpin->setMaximum(1);
    form->addRow("Center", centerSpin);

    rotationSpin = new QDoubleSpinBox;
    rotationSpin->setSuffix(QStringLiteral("°"));
    rotationSpin->setMinimum(-360.0);
    rotationSpin->setMaximum(360.0);
    form->addRow("Rotation", rotationSpin);

    bendSpin = new QDoubleSpinBox;
    bendSpin->setSuffix(QStringLiteral("°"));
    bendSpin->setMinimum(-180);
    bendSpin->setMaximum(180);
    form->addRow("Bend", bendSpin);

    lengthSpin = new QDoubleSpinBox;
    lengthSpin->setSuffix(QStringLiteral(" m"));
    lengthSpin->setMinimum(.1);
    lengthSpin->setMaximum(20);
    form->addRow("Length", lengthSpin);

    form->addSection("Transform");

    positionEdit = new Vector3Edit(Vector3Edit::Distance);
    form->addRow("Position", positionEdit);

    rotationEdit = new Vector3Edit(Vector3Edit::Angle);
    form->addRow("Rotation", rotationEdit);
}


PixelStripEditorWidget::PixelStripEditorWidget(PixelStrip *t_strip, QWidget *parent): QWidget{parent},m_impl(new Impl)
{
    QVBoxLayout *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(m_impl->form);

    setSizePolicy(QSizePolicy{QSizePolicy::MinimumExpanding, QSizePolicy::Maximum});

    connect(m_impl->nameEdit, &QLineEdit::textEdited, this, &PixelStripEditorWidget::setName);
    connect(m_impl->offsetSpin, &QSpinBox::valueChanged, this, &PixelStripEditorWidget::setDMXOffset);
    connect(m_impl->universeSpin, &QSpinBox::valueChanged, this, &PixelStripEditorWidget::setUniverse);
    connect(m_impl->centerSpin, &QDoubleSpinBox::valueChanged, this, &PixelStripEditorWidget::setCenter);
    connect(m_impl->bendSpin, &QDoubleSpinBox::valueChanged, this, &PixelStripEditorWidget::setBend);
    connect(m_impl->rotationSpin, &QDoubleSpinBox::valueChanged, this, &PixelStripEditorWidget::setAngle);
    connect(m_impl->lengthSpin, &QDoubleSpinBox::valueChanged, this, &PixelStripEditorWidget::setLength);
    connect(m_impl->pixelCountSpin, &QSpinBox::valueChanged, this, &PixelStripEditorWidget::setPixelCount);
    connect(m_impl->positionEdit, &Vector3Edit::valueChanged, this, &PixelStripEditorWidget::setPosition);
    connect(m_impl->rotationEdit, &Vector3Edit::valueChanged, this, &PixelStripEditorWidget::setRotation);

    m_impl->pixelStrip = t_strip;
    // Keeps the tag row live if a tag is added/removed from outside this
    // editor - e.g. dropped onto this object's row in the Project panel.
    connect(t_strip, &SceneObject::metadataChanged, m_impl->tagEditor, &TagEditorWidget::refresh);
    connect(t_strip, &SceneObject::metadataChanged, this, &PixelStripEditorWidget::refreshEnd);

    m_impl->nameEdit->setText(t_strip->name());
    m_impl->tagEditor->refresh();
    m_impl->universeSpin->setValue(t_strip->universe());
    m_impl->bendSpin->setValue(t_strip->bend());
    m_impl->centerSpin->setValue(t_strip->center());
    m_impl->pixelCountSpin->setValue(t_strip->pixelCount());
    m_impl->offsetSpin->setValue(t_strip->dmxOffset());
    m_impl->lengthSpin->setValue(t_strip->length());
    m_impl->rotationSpin->setValue(t_strip->angle());
    connect(t_strip, &SceneObject::positionChanged, this, &PixelStripEditorWidget::refreshTransform);
    connect(t_strip, &SceneObject::rotationChanged, this, &PixelStripEditorWidget::refreshTransform);

    m_impl->positionEdit->setValue(t_strip->position());
    m_impl->rotationEdit->setValue(t_strip->rotation());
    refreshEnd();
}

PixelStripEditorWidget::~PixelStripEditorWidget()
{

}

void PixelStripEditorWidget::setName(const QString & t_value)
{
    m_impl->pixelStrip->setName(t_value);
}

void PixelStripEditorWidget::setDMXOffset(int t_value)
{
    m_impl->pixelStrip->setDMXOffset(t_value);
}

void PixelStripEditorWidget::setUniverse(int t_value)
{
    m_impl->pixelStrip->setUniverse(t_value);
}

void PixelStripEditorWidget::setPixelCount(int t_value)
{
    m_impl->pixelStrip->setPixelCount(t_value);
}

void PixelStripEditorWidget::setLength(float t_value)
{
    m_impl->pixelStrip->setLength(t_value);
}

void PixelStripEditorWidget::setCenter(float t_value)
{
    m_impl->pixelStrip->setCenter(t_value);
}

void PixelStripEditorWidget::setAngle(float t_value)
{
    m_impl->pixelStrip->setAngle(t_value);
}

void PixelStripEditorWidget::setBend(float t_value)
{
    m_impl->pixelStrip->setBend(t_value);
}

void PixelStripEditorWidget::setPosition(const QVector3D &t_value)
{
    m_impl->pixelStrip->setPosition(t_value);
}

void PixelStripEditorWidget::setRotation(const QVector3D &t_value)
{
    m_impl->pixelStrip->setRotation(t_value);
}

void PixelStripEditorWidget::refreshEnd()
{
    const PixelStrip *strip = m_impl->pixelStrip;
    int universe = strip->universe();
    int channel = strip->dmxOffset();
    if(strip->pixelCount() > 0)
    {
        strip->pixelAddress(strip->pixelCount() - 1, &universe, &channel);
        channel += PixelSource::ChannelsPerPixel - 1;
    }
    // Channels shown 1-based, as on a controller.
    m_impl->endLabel->setText(QString("Universe %1, channel %2").arg(universe).arg(channel + 1));
}

void PixelStripEditorWidget::refreshTransform()
{
    QSignalBlocker pb(m_impl->positionEdit);
    QSignalBlocker rb(m_impl->rotationEdit);
    m_impl->positionEdit->setValue(m_impl->pixelStrip->position());
    m_impl->rotationEdit->setValue(m_impl->pixelStrip->rotation());
}







class PixelStrip::Impl {
public:
    // Kept for the visualizer's future use (physical strip geometry) - no
    // longer feeds a positions() override; see PixelStrip.h.
    double center = .5;
    double angle = 0;
    double bend = 0;
    double length = 1;
    int offset = 0;
    int pixelCount = 100;
    int universe = 1;
};

PixelStrip::PixelStrip(SceneObject *t_parent) : SceneObject("pixelstrip", t_parent),m_impl(new Impl)
{
}

PixelStrip::~PixelStrip()
{
    delete m_impl;
}

QWidget *PixelStrip::createEditor()
{
    return new PixelStripEditorWidget(this);
}

double PixelStrip::center() const
{
    return m_impl->center;
}

double PixelStrip::angle() const
{
    return m_impl->angle;
}

double PixelStrip::bend() const
{
    return m_impl->bend;
}

double PixelStrip::length() const
{
    return m_impl->length;
}

int PixelStrip::pixelCount() const
{
    return m_impl->pixelCount;
}

void PixelStrip::setPixelCount(int t_value)
{
    m_impl->pixelCount = t_value;
    triggerUpdate();
}

void PixelStrip::setCenter(double t_value)
{
    m_impl->center = t_value;
    triggerUpdate();
}

void PixelStrip::setAngle(double t_value)
{
    m_impl->angle = t_value;
    triggerUpdate();
}

void PixelStrip::setLength(double t_value)
{
    m_impl->length = t_value;
    triggerUpdate();
}

void PixelStrip::setBend(double t_value)
{
    m_impl->bend = t_value;
    triggerUpdate();
}

void PixelStrip::setDMXOffset(int offset)
{
    m_impl->offset = offset;
    triggerUpdate();
}

void PixelStrip::setUniverse(int universe)
{
    m_impl->universe = universe;
    triggerUpdate();
}

QByteArray PixelStrip::sourceUniqueId() const
{
    return uniqueId();
}

int PixelStrip::dmxOffset() const
{
    return m_impl->offset;
}

int PixelStrip::dmxSize() const
{
    return m_impl->pixelCount * ChannelsPerPixel;
}

int PixelStrip::universe() const
{
    return m_impl->universe;
}

void PixelStrip::process(ProcessContext &t_context, const QVector<QPointF> &t_positions, double t_blend) const
{
    PixelSource::process(t_context, t_positions, t_blend);
}

void PixelStrip::readFromJson(const QJsonObject &t_json, const LoadContext &t_context)
{
    SceneObject::readFromJson(t_json, t_context);

    m_impl->length = t_json.value("length").toDouble(m_impl->length);
    m_impl->center = t_json.value("center").toDouble(m_impl->center);
    m_impl->angle = t_json.value("angle").toDouble(m_impl->angle);
    m_impl->bend = t_json.value("bend").toDouble(m_impl->bend);
    m_impl->offset = t_json.value("offset").toInt(m_impl->offset);
    m_impl->pixelCount = t_json.value("pixelCount").toInt(m_impl->pixelCount);
    m_impl->universe = t_json.value("universe").toInt(m_impl->universe);
}

void PixelStrip::writeToJson(QJsonObject &t_json) const
{
    SceneObject::writeToJson(t_json);

    t_json.insert("length", m_impl->length);
    t_json.insert("center", m_impl->center);
    t_json.insert("angle", m_impl->angle);
    t_json.insert("bend", m_impl->bend);
    t_json.insert("offset", m_impl->offset);
    t_json.insert("pixelCount", m_impl->pixelCount);
    t_json.insert("universe", m_impl->universe);
}

} // namespace photon
