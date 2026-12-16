#include "FailureEventLoader.h"

#include "QtSharedOrm/OrmManager.h"

#include <QHash>
#include <QSqlQuery>

QList<FailureEvent*> FailureEventBundle::all() const
{
    QList<FailureEvent*> out;
    out.reserve(static_cast<int>(owned.size()));
    for (const auto& node : owned)
        out.append(node.get());
    return out;
}

FailureEventBundle loadProjectFailureEvents(const QString& projectUuid)
{
    FailureEventBundle bundle;
    if (projectUuid.isEmpty() || !OrmManager::instance().isOpen())
        return bundle;

    struct Pending {
        QString parentId;
        FailureEvent* event = nullptr;
    };
    QVector<Pending> pending;
    QHash<QString, FailureEvent*> byId;

    QSqlQuery q(OrmManager::instance().database());
    q.prepare(QStringLiteral(
        "SELECT id, IFNULL(description,''), IFNULL(owner,''), IFNULL(parentId,''), "
        "IFNULL(phaseNumber,-1), IFNULL(severity,1), IFNULL(occurrence,1), IFNULL(detection,10), "
        "IFNULL(failureModeCode,''), IFNULL(probLevel,''), IFNULL(riskIndex,0), "
        "IFNULL(bindingRole,''), IFNULL(lambda,0) "
        "FROM fmea_failure_event "
        "WHERE owner IN (SELECT uuid FROM ReliabilityModule WHERE project_uuid=?)"));
    q.addBindValue(projectUuid);
    if (!q.exec())
        return bundle;

    while (q.next()) {
        auto event = std::make_unique<FailureEvent>();
        event->id = q.value(0).toString().toStdString();
        event->description = q.value(1).toString().toStdString();
        event->owner = q.value(2).toString().toStdString();
        event->phaseNumber = q.value(4).toInt();
        event->sod.severity = q.value(5).toInt();
        event->sod.occurrence = q.value(6).toInt();
        event->sod.detection = q.value(7).toInt();
        const QString code = q.value(8).toString().trimmed();
        if (!code.isEmpty())
            event->attributes["failure_mode_code"] = code.toStdString();
        event->sod.probLevel = q.value(9).toString().trimmed().toStdString();
        event->sod.riskIndex = q.value(10).toInt();
        const QString binding = q.value(11).toString().trimmed();
        if (!binding.isEmpty())
            event->attributes["bindingRole"] = binding.toStdString();
        event->lambda = q.value(12).toDouble();
        Pending row;
        row.parentId = q.value(3).toString();
        row.event = event.get();
        byId.insert(q.value(0).toString(), event.get());
        pending.push_back(row);
        bundle.owned.push_back(std::move(event));
    }

    for (const Pending& row : pending) {
        if (row.parentId.isEmpty())
            continue;
        FailureEvent* parent = byId.value(row.parentId);
        if (!parent)
            continue;
        row.event->parentEvent = parent;
        parent->childEvents.push_back(row.event);
    }

    q.prepare(QStringLiteral(
        "SELECT e.id, e.eventId, IFNULL(e.description,''), IFNULL(e.localEffect,''), "
        "IFNULL(e.cascadingEffect,''), IFNULL(e.finalEffect,''), IFNULL(e.severity,0), "
        "IFNULL(e.severityRationale,''), IFNULL(e.localSeverity,0), IFNULL(e.cascadingSeverity,0) "
        "FROM fmea_failure_effect e "
        "JOIN fmea_failure_event ev ON ev.id = e.eventId "
        "WHERE ev.owner IN (SELECT uuid FROM ReliabilityModule WHERE project_uuid=?)"));
    q.addBindValue(projectUuid);
    if (!q.exec())
        return bundle;

    while (q.next()) {
        FailureEvent* event = byId.value(q.value(1).toString());
        if (!event)
            continue;
        auto effect = std::make_shared<FailureEffect>();
        effect->id = q.value(0).toString().toStdString();
        effect->description = q.value(2).toString().toStdString();
        effect->localEffect = q.value(3).toString().toStdString();
        effect->cascadingEffect = q.value(4).toString().toStdString();
        effect->finalEffect = q.value(5).toString().toStdString();
        int severity = q.value(6).toInt();
        if (severity < 1)
            severity = event->sod.severity;
        effect->severity = severity;
        effect->localSeverity = q.value(8).toInt();
        effect->cascadingSeverity = q.value(9).toInt();
        if (effect->localSeverity < 1)
            effect->localSeverity = severity;
        if (effect->cascadingSeverity < 1)
            effect->cascadingSeverity = severity;
        effect->severityRationale = q.value(7).toString().toStdString();
        effect->attributes[FailureEffectAttributeKeys::kEffectProvenance] =
            FailureEffectAttributeKeys::kEffectProvenanceUser;
        event->addEffect(effect);
    }

    q.prepare(QStringLiteral(
        "SELECT c.id, c.eventId, IFNULL(c.description,''), IFNULL(c.type,0), IFNULL(c.detection,10) "
        "FROM fmea_control c "
        "JOIN fmea_failure_event ev ON ev.id = c.eventId "
        "WHERE ev.owner IN (SELECT uuid FROM ReliabilityModule WHERE project_uuid=?)"));
    q.addBindValue(projectUuid);
    if (!q.exec())
        return bundle;
    while (q.next()) {
        FailureEvent* event = byId.value(q.value(1).toString());
        if (!event)
            continue;
        auto control = std::make_unique<Control>();
        control->id = q.value(0).toString().toStdString();
        control->description = q.value(2).toString().toStdString();
        control->type = static_cast<ControlType>(q.value(3).toInt());
        control->detection = q.value(4).toInt();
        event->controls.push_back(control.get());
        bundle.controls.push_back(std::move(control));
    }
    return bundle;
}
