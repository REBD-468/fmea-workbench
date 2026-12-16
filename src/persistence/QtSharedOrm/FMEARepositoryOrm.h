#pragma once

#include "QtSharedOrmGlobal.h"

#include <QObject>
#include <QList>
#include <optional>
#include <vector>

#include "core/Domain/FMEA.h"
#include "core/Domain/FmeaTemplateRule.h"
#include "OrmManager.h"
#include "FMEAEntities.h"


// FMEA 聚合的仓储封装：
// - 面向领域模型（FailureEvent / FailureEffect / Control）
// - 使用 QtSharedOrm 的 AutoOrm + OrmManager 自动建表、upsert
class QTSHAREDORM_EXPORT FMEARepositoryOrm : public QObject
{
    Q_OBJECT
public:
    explicit FMEARepositoryOrm(QObject* parent = nullptr);

    // 保存一棵 FailureEvent 树（包括其子事件、effects、controls）
    // rootParentId：根事件的父 id（通常为空字符串，用于支持挂接到更高层节点）
    /**
     * Prompt:
     * 业务需求：
     * 1. 以 FailureEvent 为聚合根保存 FMEA 树。
     * 2. 每个事件同步保存子事件、FailureEffect 和 Control。
     * 3. saveFailureEventForest 必须用一次事务保存多棵根树，支持批量导入/保存。
     * 4. 删除事件聚合时必须清理 effects/controls，避免历史分析读取脏数据。
     *
     * 【离线维护指南】：如果 FMEA 聚合新增子表，必须同步修改 saveEventRecursive、removeEventAggregateById 和 ensureTables。
     */
    bool saveFailureEventTree(const FailureEvent& root,
                              const std::string& rootParentId = std::string());

    /** 多棵互不相交的根树在一次事务中写入，避免每根一次 commit（大量根时导入/保存极慢） */
    bool saveFailureEventForest(const std::vector<const FailureEvent*>& roots,
                                const std::string& rootParentId = std::string());

    // 按主键加载单个 FailureEvent（不重建树，不附带 effects/controls）
    std::optional<FailureEvent> findEventById(const QString& id) const;

    // 按 parentId 列出子事件（根事件传空字符串，即 parentId = ''）
    QList<FailureEvent> listEventsByParentId(const QString& parentId) const;

    // 加载指定事件的所有 FailureEffect（eventId 外键）
    QList<FailureEffect> listEffectsByEventId(const QString& eventId) const;

    // 加载指定事件的所有 Control（eventId 外键）
    QList<Control> listControlsByEventId(const QString& eventId) const;

    // 删除指定 id 的事件（以及其下的 effects / controls）
    bool removeEventAggregateById(const QString& id);

private:
    bool ensureTables() const;
    bool saveEventRecursive(const FailureEvent& ev,
                            const std::string& parentId,
                            QSqlDatabase& db) const;
};

