#ifndef PARAMETER_P_H
#define PARAMETER_P_H

#include <QMutex>
#include "parameter.h"

namespace keira
{
    class Parameter::Impl
    {
    public:
        Impl(Parameter*);
        void connectOutput(Parameter *);
        void connectInput(Parameter *);
        void disconnectOutput(Parameter *);
        void disconnectInput(Parameter *);
        int connectionOptions = 0;
        QByteArray id;
        QByteArray typeId;
        QString name;
        QString description;
        Node *node = nullptr;
        QVector<Parameter*> inputParams;
        QVector<Parameter*> outputParams;
        // Guards value: the GUI thread sets values (parameter widgets) while
        // the eval thread reads and sets them. A QVariant holding shared data
        // (a palette, a pixel list) isn't safe to assign while another thread
        // copies it.
        mutable QMutex valueMutex;
        QVariant value;
        QVariant defaultValue;
        int layoutOptions = LayoutNone;
        bool isDirty = true;
        bool testValueForChange = true;
        Parameter *facade = nullptr;

    };
}

#endif // PARAMETER_P_H
