#pragma once

#include "CCGTypes.h"
#include <QObject>
#include <QList>

class QSqlDatabase;

/** CCG 数据仓储：项目库 ccg_group + ccg_group_member 表的建表、加载、保存 */
class CCGRepository : public QObject
{
    Q_OBJECT
public:
    explicit CCGRepository(QObject* parent = nullptr);

    /** 确保 ccg_group、ccg_group_member 表存在；无项目或未打开时返回 false */
    bool ensureTables() const;

    /** 加载当前项目全部共因组（含成员 cause_ids）；库未打开返回空列表 */
    QList<CCGGroup> loadAll() const;

    /** 保存单组（主表 upsert；成员表先删后插） */
    bool saveGroup(const CCGGroup& group) const;

    /** 保存全部组（先清空两表再逐组插入；用于导入/替换） */
    bool saveAll(const QList<CCGGroup>& groups) const;

    /** 向指定组添加一个 cause_id；若已存在则忽略 */
    bool addMember(const QString& groupId, const QString& causeId) const;

    /** 从指定组移除一个 cause_id */
    bool removeMember(const QString& groupId, const QString& causeId) const;

    /** 删除整组（主表 + 成员表） */
    bool deleteGroup(const QString& groupId) const;

    /** 查询某组的成员数 */
    int memberCount(const QString& groupId) const;

    /** 查询某组全部成员 cause_id（有序） */
    QStringList memberIdsForGroup(const QString& groupId) const;

    /** 根据 cause_id 查所属组 id 列表（用于 FC 卡片圆点） */
    QStringList groupIdsForCause(const QString& causeId) const;

    /** 按 id 读取组元数据（含 color）；未找到返回 false */
    bool findGroupById(const QString& groupId, CCGGroup* out) const;
};
