#pragma once

#include "QtSharedOrmGlobal.h"

#include <QObject>
#include <QString>

#include "core/Domain/FmeaTemplateRule.h"

// Entity for table: fmea_template_rule (PK: id)
class QTSHAREDORM_EXPORT FmeaTemplateRuleEntity : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QString id            MEMBER m_id)
    Q_PROPERTY(QString template_name MEMBER m_template_name)
    Q_PROPERTY(QString source_field  MEMBER m_source_field)
    Q_PROPERTY(QString group_name    MEMBER m_group_name)
    Q_PROPERTY(int     role          MEMBER m_role)
    Q_PROPERTY(int     level         MEMBER m_level)
    Q_PROPERTY(int     group_key     MEMBER m_group_key)
    Q_PROPERTY(int     enabled       MEMBER m_enabled)
    Q_PROPERTY(QString comment       MEMBER m_comment)
    Q_PROPERTY(QString semantic_label MEMBER m_semantic_label)

public:
    explicit FmeaTemplateRuleEntity(QObject* parent = nullptr)
        : QObject(parent)
    {}

    QString m_id;
    QString m_template_name;
    QString m_source_field;
    QString m_group_name;
    int     m_role      = static_cast<int>(FmeaTemplateRule::Role::FailureModeName);
    int     m_level     = static_cast<int>(FmeaTemplateRule::Level::Event);
    int     m_group_key = 0; // 0/1
    int     m_enabled   = 1; // 0/1
    QString m_comment;
    QString m_semantic_label;

    // Domain -> Entity
    static FmeaTemplateRuleEntity* fromDomain(const FmeaTemplateRule& r,
                                              QObject* parent = nullptr)
    {
        auto* e = new FmeaTemplateRuleEntity(parent);
        e->m_id            = QString::fromUtf8(r.id);
        e->m_template_name = QString::fromUtf8(r.templateName);
        e->m_source_field  = QString::fromUtf8(r.sourceField);
        e->m_group_name    = QString::fromUtf8(r.groupName);
        e->m_role          = static_cast<int>(r.role);
        e->m_level         = static_cast<int>(r.level);
        e->m_group_key     = r.groupKey ? 1 : 0;
        e->m_enabled       = r.enabled  ? 1 : 0;
        e->m_comment       = QString::fromUtf8(r.comment);
        e->m_semantic_label = QString::fromUtf8(r.semanticLabel);
        return e;
    }

    // Entity -> Domain
    FmeaTemplateRule toDomain() const
    {
        FmeaTemplateRule r;
        r.id           = m_id.toUtf8().toStdString();
        r.templateName = m_template_name.toUtf8().toStdString();
        r.sourceField  = m_source_field.toUtf8().toStdString();
        r.groupName    = m_group_name.toUtf8().toStdString();
        r.role         = static_cast<FmeaTemplateRule::Role>(m_role);
        r.level        = static_cast<FmeaTemplateRule::Level>(m_level);
        r.groupKey     = (m_group_key != 0);
        r.enabled      = (m_enabled   != 0);
        r.comment      = m_comment.toUtf8().toStdString();
        r.semanticLabel = m_semantic_label.toUtf8().toStdString();
        return r;
    }
};

