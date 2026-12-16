#pragma once

#include "core/Domain/FMEA.h"

#include <QList>
#include <QString>
#include <memory>
#include <vector>

struct FailureEventBundle {
    std::vector<std::unique_ptr<Control>> controls;
    std::vector<std::unique_ptr<FailureEvent>> owned;
    QList<FailureEvent*> all() const;
};

FailureEventBundle loadProjectFailureEvents(const QString& projectUuid);
