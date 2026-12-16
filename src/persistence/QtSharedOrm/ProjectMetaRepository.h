#pragma once
#include "QtSharedOrmGlobal.h"
#include <QSqlDatabase>
#include <QMap>
#include <QString>

class BaseDbContext; // 向后兼容声明

class QTSHAREDORM_EXPORT ProjectMetaRepository
{
public:
    // 新：直接使用外部提供的数据库连接（推荐：传 OrmManager::instance().database()）
    explicit ProjectMetaRepository(BaseDbContext* context);

    bool isValid() const;

    // 保持签名不变，内部对齐 OrmManager 的列名，忽略 path
    bool insertProjectInfo(const QString& name,
        const QString& uuid,
        const QString& path,
        int hierarchyRule,
        int fmecaTemplate,
        bool multiMissionProfile,
        const QString& fmSourceScopesJson = QString(),
        int fmeaType = 0) const;

    bool loadSingleProjectInfo(QString& name,
        QString& uuid,
        int& hierarchyRule,
        int& fmecaTemplate,
        bool& multiMissionProfile,
        QString* fmSourceScopesJson = nullptr,
        int* fmeaType = nullptr) const;

    bool findFirstProjectUuid(QString& uuidOut) const;

    // 删除“创建表”逻辑，改为无操作直接返回 true（保持调用点不变）
    bool ensureProjectMemoSchema() const;

    bool upsertMemo(const QString& projectUuid,
        const QString& memoKey,
        const QString& memoValue,
        const QString& updatedAt) const;

    QMap<QString, QString> loadMemoMap(const QString& projectUuid) const;

private:
    QSqlDatabase m_db;
};