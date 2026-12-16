/*
 * DRBD 实施计划 L4 D1-D3：SQLite 初始化中的 Drbd* 表 DDL 与 RBD GraphDocument 域隔离（见 initializeReliabilityLabSqliteSchema 内「4d) DRBD」）
 * docs/DRBD-编辑器与多阶段实施计划.md
 */
#include "OrmManager.h"
#include "AutoOrm.h"
#include "OrmRepository.h"

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>    
#include <QSqlRecord>
#include <QFileInfo>
#include <QFile>
#include <QThread>
namespace {
void initializeReliabilityLabSqliteSchema(QSqlDatabase& db, QSqlError& lastErr);

bool sqliteQuickCheckOk(QSqlDatabase& db)
{
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("PRAGMA quick_check;")))
        return false;
    if (!q.next())
        return false;
    return q.value(0).toString().compare(QStringLiteral("ok"), Qt::CaseInsensitive) == 0;
}

bool isIgnorableSqliteDeleteError(const QString& errText)
{
    return errText.contains(QStringLiteral("no such table"), Qt::CaseInsensitive);
}

void resetSqliteSessionState(QSqlDatabase& db, bool& inTransactionFlag)
{
    if (!db.isValid() || !db.isOpen())
        return;
    QSqlQuery q(db);
    (void)q.exec(QStringLiteral("ROLLBACK"));
    inTransactionFlag = false;
}
}

// 单例获取：返回全局唯一的 OrmManager
OrmManager& OrmManager::instance()
{
    static OrmManager g_mgr;
    return g_mgr;
}

// 构造函数：Qt QObject 基类初始化
OrmManager::OrmManager(QObject* parent)
    : QObject(parent)
{
}

// 设置外部数据库连接：替换内部连接与相关状态
void OrmManager::setDatabase(const QSqlDatabase& db)
{
    m_db = db;
    m_connName = db.isValid() ? db.connectionName() : QString();
    m_dbFilePath.clear(); // 外部设置 db 时无法保证文件路径
    m_lastError = QSqlError();
    m_inTransaction = false;
}

// 打开 SQLite 数据库：根据 filePath 与 connName 建立/复用 Qt 连接
// - 若已有已打开的连接，则校验连接名与文件路径保持一致
// - 打开成功后记录连接信息并创建内置表（project_memo）
bool OrmManager::openSQLite(const QString& filePath, const QString& connName)
{
    // 若当前已经有打开的连接，判断是否与请求一致
    if (m_db.isValid() && m_db.isOpen()) {
        if (!m_connName.isEmpty() && m_connName != connName) {
            QString msg = QStringLiteral("OrmManager::openSQLite: connection already open with name '%1', "
                                         "requested different name '%2'")
                              .arg(m_connName, connName);
            ORM_LOG_WARN(msg);
            return false;
        }
        if (!m_dbFilePath.isEmpty() && QFileInfo(m_dbFilePath).absoluteFilePath() != QFileInfo(filePath).absoluteFilePath()) {
            ORM_LOG_INFO(QStringLiteral("OrmManager::openSQLite: switching database from '%1' to '%2'")
                            .arg(m_dbFilePath, filePath));
            close();
        } else {
            // 相同连接名 + 相同文件，认为重复打开，直接返回成功
            return true;
        }
    }

    // 获取或创建 Qt 连接（需 bin/Qt6Sql.dll + bin/sqldrivers/qsqlite.dll）
    if (!QSqlDatabase::isDriverAvailable(QStringLiteral("QSQLITE"))) {
        const QStringList drivers = QSqlDatabase::drivers();
        m_lastError = QSqlError(
            QStringLiteral("QSQLITE"),
            QStringLiteral("Driver not loaded. Available drivers: [%1]. "
                           "Ensure bin/Qt6Sql.dll and bin/sqldrivers/qsqlite.dll exist beside the exe.")
                .arg(drivers.join(QLatin1Char(','))),
            QSqlError::ConnectionError);
        ORM_LOG_ERROR(QStringLiteral("OrmManager::openSQLite failed: %1")
                          .arg(m_lastError.text()));
        return false;
    }
    QSqlDatabase db = QSqlDatabase::contains(connName)
        ? QSqlDatabase::database(connName)
        : QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connName);

    db.setDatabaseName(filePath);
    if (!db.open()) {
        m_lastError = db.lastError();
        ORM_LOG_ERROR(QStringLiteral("OrmManager::openSQLite failed: %1")
                          .arg(m_lastError.text()));
        return false;
    }

    // 已有文件时先做完整性检查，避免在损坏库上继续建表/写入导致后续事务全部失败
    if (QFileInfo::exists(filePath) && QFileInfo(filePath).size() > 0 && !sqliteQuickCheckOk(db)) {
        m_lastError = QSqlError(QString(),
                                QStringLiteral("database disk image is malformed"),
                                QSqlError::ConnectionError);
        ORM_LOG_ERROR(QStringLiteral("OrmManager::openSQLite: integrity check failed for '%1'")
                          .arg(filePath));
        db.close();
        if (QSqlDatabase::contains(connName))
            QSqlDatabase::removeDatabase(connName);
        return false;
    }

    // 记录连接状态
    m_db = db;
    m_connName = connName;
    m_dbFilePath = filePath;
    m_lastError = QSqlError();
    m_inTransaction = false;

    //ORM_LOG_INFO(QStringLiteral("OrmManager::openSQLite success: '%1' (connName=%2)")
    //                 .arg(filePath, connName));

    initializeReliabilityLabSqliteSchema(m_db, m_lastError);

    if (!sqliteQuickCheckOk(m_db)) {
        ORM_LOG_ERROR(QStringLiteral("OrmManager::openSQLite: post-init integrity check failed for '%1'")
                          .arg(filePath));
        close();
        return false;
    }

    return true;
}

namespace {
void initializeReliabilityLabSqliteSchema(QSqlDatabase& db, QSqlError& lastErr)
{
    // 在 db.open() 成功后、记录连接状态前或后，执行一次外键开关
    QSqlQuery pragma(db);
    pragma.exec(QStringLiteral("PRAGMA foreign_keys = ON;"));
    // 批量写入/读图 ORM 场景：WAL + NORMAL 降低 fsync 开销（单机桌面项目可接受）
    if (!pragma.exec(QStringLiteral("PRAGMA journal_mode=WAL;")))
        ORM_LOG_WARN(QStringLiteral("PRAGMA journal_mode=WAL failed: %1").arg(pragma.lastError().text()));
    if (!pragma.exec(QStringLiteral("PRAGMA synchronous=NORMAL;")))
        ORM_LOG_WARN(QStringLiteral("PRAGMA synchronous=NORMAL failed: %1").arg(pragma.lastError().text()));

    // 初始化表结构（先父表，再子表）
    QSqlQuery q(db);

    // 1) 父表：project_info
    const QString createProjectInfo = QStringLiteral(
        "CREATE TABLE IF NOT EXISTS project_info(\n"
        "  project_name          TEXT,\n"
        "  project_uuid          TEXT NOT NULL,\n"
        "  showid_hierarchy_rule INTEGER,\n"
        "  fmeca_template        TEXT,\n"
        "  multi_mission_profile INTEGER,\n"
        "  fm_source_scopes      TEXT,\n"
        "  PRIMARY KEY(project_uuid)\n"
        ")");
    if (!q.exec(createProjectInfo)) {
        lastErr = q.lastError();
        ORM_LOG_ERROR(QStringLiteral("Create table project_info failed: %1").arg(lastErr.text()));
    } else {
        // 迁移：旧项目库可能缺失列；列名 name 与 ProjectInfoEntity::project_name 对齐为 project_name
        if (q.exec(QStringLiteral("PRAGMA table_info(project_info)"))) {
            QStringList cols;
            while (q.next())
                cols.append(q.value(1).toString());
            if (!cols.contains(QStringLiteral("fm_source_scopes")))
                q.exec(QStringLiteral("ALTER TABLE project_info ADD COLUMN fm_source_scopes TEXT"));
            if (cols.contains(QStringLiteral("name")) && !cols.contains(QStringLiteral("project_name"))) {
                if (!q.exec(QStringLiteral("ALTER TABLE project_info RENAME COLUMN name TO project_name"))) {
                    ORM_LOG_WARN(QStringLiteral("Migrate project_info.name -> project_name failed: %1")
                                       .arg(q.lastError().text()));
                }
            }
            if (!cols.contains(QStringLiteral("fmea_type")))
                q.exec(QStringLiteral("ALTER TABLE project_info ADD COLUMN fmea_type INTEGER DEFAULT 0"));
        }
    }
    //else {
    //   // ORM_LOG_INFO(QStringLiteral("Table 'project_info' ready."));
    //}

    // 2) 子表：project_memo，引用 project_info(project_uuid)
    const QString createProjectMemo = QStringLiteral(
        "CREATE TABLE IF NOT EXISTS project_memo(\n"
        "  project_uuid TEXT NOT NULL,\n"
        "  memo_key     TEXT NOT NULL,\n"
        "  memo_value   TEXT,\n"
        "  updated_at TEXT,"
        "  PRIMARY KEY(project_uuid, memo_key),\n"
        "  FOREIGN KEY(project_uuid) REFERENCES project_info(project_uuid)\n"
        "    ON UPDATE CASCADE ON DELETE CASCADE\n"
        ")");
    if (!q.exec(createProjectMemo)) {
        lastErr = q.lastError();
        ORM_LOG_ERROR(QStringLiteral("Create table project_memo failed: %1").arg(lastErr.text()));
    }
    //else {
    //    ORM_LOG_INFO(QStringLiteral("Table 'project_memo' ready."));
    //}

    // ---------------- 领域模型表（core/domain） ----------------
    // 3) 父表：ReliabilityModule（模块）——与 Entity 属性对齐（驼峰命名）
    const QString createReliabilityModule = QStringLiteral(
        "CREATE TABLE IF NOT EXISTS ReliabilityModule(\n"
        "  uuid                TEXT NOT NULL,\n"
        "  name                TEXT,\n"
        "  showId              TEXT,\n"
        "  description         TEXT,\n"
        "  moduleType          TEXT,\n"
        "  parentUuid          TEXT,\n"
        "  childrenUuids       TEXT,\n"
        "  reliability         REAL,\n"
        "  failureRate         REAL,\n"
        "  mttf                REAL,\n"
        "  mtbf                REAL,\n"
        "  mttr                REAL,\n"
        "  cost                REAL,\n"
        "  weight              REAL,\n"
        "  count               INTEGER,\n"
        "  voteCount           INTEGER,\n"
        "  workingTimeFactor   REAL,\n"
        "  project_uuid        TEXT,\n"
        "  PRIMARY KEY(uuid),\n"
        "  FOREIGN KEY(project_uuid) REFERENCES project_info(project_uuid)\n"
        "    ON UPDATE CASCADE ON DELETE CASCADE\n"
        ")");
    if (!q.exec(createReliabilityModule)) {
        lastErr = q.lastError();
        ORM_LOG_ERROR(QStringLiteral("Create table ReliabilityModule failed: %1").arg(lastErr.text()));
    }
    //else {
    //    ORM_LOG_INFO(QStringLiteral("Table 'ReliabilityModule' ready."));
    //}

    // 3b) RBDPhaseTask：须在 GraphDocument 之前创建（外键 phase_task_id -> task_id）
    const QString createRbdPhaseTask = QStringLiteral(
        "CREATE TABLE IF NOT EXISTS RBDPhaseTask(\n"
        "  task_id            TEXT NOT NULL,\n"
        "  module_uuid        TEXT NOT NULL,\n"
        "  enable             INTEGER,\n"
        "  task_phase         INTEGER,\n"
        "  task_name          TEXT,\n"
        "  task_describe      TEXT,\n"
        "  rbd_model_id       TEXT,\n"
        "  task_flow_chart    TEXT,\n"
        "  sub_task_flow_charts TEXT,\n"
        "  task_time          REAL,\n"
        "  confi_level        REAL,\n"
        "  start_time         REAL,\n"
        "  aging_temp         REAL,\n"
        "  target_rate        REAL,\n"
        "  str_failure_rate   TEXT,\n"
        "  str_mttrs          TEXT,\n"
        "  reliability        REAL,\n"
        "  PRIMARY KEY(task_id),\n"
        "  FOREIGN KEY(module_uuid) REFERENCES ReliabilityModule(uuid)\n"
        "    ON UPDATE CASCADE ON DELETE CASCADE\n"
        ")");
    if (!q.exec(createRbdPhaseTask)) {
        lastErr = q.lastError();
        ORM_LOG_ERROR(QStringLiteral("Create table RBDPhaseTask failed: %1").arg(lastErr.text()));
    }

    // 3c) AssembledMission：运行时装配的 Mission（阶段顺序、时长、InterPhaseLink 诊断快照）
    const QString createAssembledMission = QStringLiteral(
        "CREATE TABLE IF NOT EXISTS AssembledMission(\n"
        "  module_uuid             TEXT NOT NULL,\n"
        "  project_uuid            TEXT,\n"
        "  mission_id              TEXT,\n"
        "  mission_name            TEXT,\n"
        "  phase_task_ids_json     TEXT,\n"
        "  phase_durations_json  TEXT,\n"
        "  link_diag_ok            INTEGER NOT NULL DEFAULT 1,\n"
        "  link_diag_errors_json  TEXT,\n"
        "  link_diag_warnings_json TEXT,\n"
        "  updated_at_iso          TEXT,\n"
        "  last_primary_metric           REAL,\n"
        "  last_primary_goal_int         INTEGER NOT NULL DEFAULT -1,\n"
        "  last_primary_phase_ordinal_k INTEGER NOT NULL DEFAULT -1,\n"
        "  last_primary_computed_at_iso TEXT,\n"
        "  last_primary_has_value        INTEGER NOT NULL DEFAULT 0,\n"
        "  PRIMARY KEY(module_uuid),\n"
        "  FOREIGN KEY(module_uuid) REFERENCES ReliabilityModule(uuid)\n"
        "    ON UPDATE CASCADE ON DELETE CASCADE\n"
        ")");
    if (!q.exec(createAssembledMission)) {
        lastErr = q.lastError();
        ORM_LOG_ERROR(QStringLiteral("Create table AssembledMission failed: %1").arg(lastErr.text()));
    } else {
        if (q.exec(QStringLiteral("PRAGMA table_info(AssembledMission)"))) {
            QStringList cols;
            while (q.next())
                cols.append(q.value(1).toString());
            if (!cols.contains(QStringLiteral("last_primary_metric")))
                q.exec(QStringLiteral("ALTER TABLE AssembledMission ADD COLUMN last_primary_metric REAL"));
            if (!cols.contains(QStringLiteral("last_primary_goal_int")))
                q.exec(QStringLiteral(
                    "ALTER TABLE AssembledMission ADD COLUMN last_primary_goal_int INTEGER NOT NULL DEFAULT -1"));
            if (!cols.contains(QStringLiteral("last_primary_phase_ordinal_k")))
                q.exec(QStringLiteral(
                    "ALTER TABLE AssembledMission ADD COLUMN last_primary_phase_ordinal_k INTEGER NOT NULL DEFAULT "
                    "-1"));
            if (!cols.contains(QStringLiteral("last_primary_computed_at_iso")))
                q.exec(QStringLiteral("ALTER TABLE AssembledMission ADD COLUMN last_primary_computed_at_iso TEXT"));
            if (!cols.contains(QStringLiteral("last_primary_has_value")))
                q.exec(QStringLiteral(
                    "ALTER TABLE AssembledMission ADD COLUMN last_primary_has_value INTEGER NOT NULL DEFAULT 0"));
        }
    }

    // 3d) AssembledInterPhaseLink：与 AssembledMission 对应的层间边明细
    const QString createAssembledInterPhaseLink = QStringLiteral(
        "CREATE TABLE IF NOT EXISTS AssembledInterPhaseLink(\n"
        "  module_uuid   TEXT NOT NULL,\n"
        "  ord           INTEGER NOT NULL,\n"
        "  phase_from    INTEGER NOT NULL,\n"
        "  phase_to      INTEGER NOT NULL,\n"
        "  node_key_from TEXT,\n"
        "  node_key_to   TEXT,\n"
        "  PRIMARY KEY(module_uuid, ord),\n"
        "  FOREIGN KEY(module_uuid) REFERENCES AssembledMission(module_uuid)\n"
        "    ON UPDATE CASCADE ON DELETE CASCADE\n"
        ")");
    if (!q.exec(createAssembledInterPhaseLink)) {
        lastErr = q.lastError();
        ORM_LOG_ERROR(QStringLiteral("Create table AssembledInterPhaseLink failed: %1")
                          .arg(lastErr.text()));
    }

    // 4) GraphDocument：图文档
    // owner_module_uuid 可为 SQL NULL（不检查外键）；一旦非 NULL 则必须在 ReliabilityModule(uuid) 中存在。
    // 注意：空字符串 '' 在 SQL 中视为非 NULL，写入前应避免或须保证父表存在对应行。
    // 支持：系统树 phase_task_id 为空；任务剖面树 phase_task_id 关联 RBDPhaseTask。
    const QString createGraphDocument = QStringLiteral(
        "CREATE TABLE IF NOT EXISTS GraphDocument(\n"
        "  id                 TEXT NOT NULL,\n"
        "  owner_module_uuid  TEXT,\n"
        "  phase_task_id      TEXT,\n"
        "  caption            TEXT,\n"
        "  created_at_iso     TEXT,\n"
        "  updated_at_iso     TEXT,\n"
        "  PRIMARY KEY(id),\n"
        "  FOREIGN KEY(owner_module_uuid) REFERENCES ReliabilityModule(uuid)\n"
        "    ON UPDATE CASCADE ON DELETE SET NULL,\n"
        "  FOREIGN KEY(phase_task_id) REFERENCES RBDPhaseTask(task_id)\n"
        "    ON UPDATE CASCADE ON DELETE CASCADE\n"
        ")");
    if (!q.exec(createGraphDocument)) {
        lastErr = q.lastError();
        ORM_LOG_ERROR(QStringLiteral("Create table GraphDocument failed: %1").arg(lastErr.text()));
    }
    //else {
    //    ORM_LOG_INFO(QStringLiteral("Table 'GraphDocument' ready."));
    //}

    // 5) GraphNode：图节点（对应 NodeEntry），归属 GraphDocument
    // 注意：node_id 是场景中的节点 ID（int），在同一图内唯一。
    const QString createGraphNode = QStringLiteral(
        "CREATE TABLE IF NOT EXISTS GraphNode(\n"
        "  rowid_internal     INTEGER PRIMARY KEY AUTOINCREMENT,\n"
        "  graph_id           TEXT NOT NULL,\n"
        "  uuid               TEXT NOT NULL,\n"
        "  showId            TEXT,\n"
        "  node_id            INTEGER NOT NULL,\n"
        "  internal_model_lib TEXT,\n"
        "  internal_class     TEXT,\n"
        "  internal_name      TEXT,\n"
        "  internal_desc      TEXT,\n"
        "  internal_content   TEXT,\n"
        "  pos_x              REAL,\n"
        "  pos_y              REAL,\n"
        "  caption            TEXT,\n"
        "  node_role          INTEGER DEFAULT 0,\n"
        "  structure_group_id TEXT,\n"
        "  internal_extended_json TEXT,\n"
        "  FOREIGN KEY(graph_id) REFERENCES GraphDocument(id)\n"
        "    ON UPDATE CASCADE ON DELETE CASCADE,\n"
        "  UNIQUE(graph_id, node_id)\n"
        ")");
    if (!q.exec(createGraphNode)) {
        lastErr = q.lastError();
        ORM_LOG_ERROR(QStringLiteral("Create table GraphNode failed: %1").arg(lastErr.text()));
    }
    {
        QSqlQuery mq(db);
        if (mq.exec(QStringLiteral("PRAGMA table_info(GraphNode)"))) {
            QStringList cols;
            while (mq.next())
                cols.append(mq.value(1).toString());
            if (!cols.contains(QStringLiteral("node_role")))
                mq.exec(QStringLiteral("ALTER TABLE GraphNode ADD COLUMN node_role INTEGER DEFAULT 0"));
            if (!cols.contains(QStringLiteral("structure_group_id")))
                mq.exec(QStringLiteral("ALTER TABLE GraphNode ADD COLUMN structure_group_id TEXT"));
            if (!cols.contains(QStringLiteral("internal_extended_json")))
                mq.exec(QStringLiteral("ALTER TABLE GraphNode ADD COLUMN internal_extended_json TEXT"));
        }
    }
    //else {
    //    ORM_LOG_INFO(QStringLiteral("Table 'GraphNode' ready."));
    //}

    // 6) GraphNodePort：节点端口（对应 NodePort），归属 GraphNode
    // port_type：'INPUT' 或 'OUTPUT'；index：端口索引；其他字段映射 graph_schema.h
    const QString createGraphNodePort = QStringLiteral(
        "CREATE TABLE IF NOT EXISTS GraphNodePort(\n"
        "  id                  INTEGER PRIMARY KEY AUTOINCREMENT,\n"
        "  node_rowid          INTEGER NOT NULL,\n"
        "  port_type           TEXT NOT NULL,\n"
        "  name                TEXT,\n"
        "  display_name        TEXT,\n"
        "  data_type           TEXT,\n"
        "  unit                TEXT,\n"
        "  description         TEXT,\n"
        "  para_type           TEXT,\n"
        "  repeated            INTEGER,\n"
        "  port_index          INTEGER,\n"
        "  FOREIGN KEY(node_rowid) REFERENCES GraphNode(rowid_internal)\n"
        "    ON UPDATE CASCADE ON DELETE CASCADE,\n"
        "  UNIQUE(node_rowid, port_type, port_index)\n"
        ")");
    if (!q.exec(createGraphNodePort)) {
        lastErr = q.lastError();
        ORM_LOG_ERROR(QStringLiteral("Create table GraphNodePort failed: %1").arg(lastErr.text()));
    }
    //else {
    //    ORM_LOG_INFO(QStringLiteral("Table 'GraphNodePort' ready."));
    //}

    // 7) GraphConnection：连线（对应 ConnectionEntry），归属 GraphDocument
    // 采用复合外键将 out/in 节点绑定到同一图下的 GraphNode(node_id)
    const QString createGraphConnection = QStringLiteral(
        "CREATE TABLE IF NOT EXISTS GraphConnection(\n"
        "  id              INTEGER PRIMARY KEY AUTOINCREMENT,\n"
        "  graph_id        TEXT NOT NULL,\n"
        "  out_node_id     INTEGER NOT NULL,\n"
        "  out_port_index  INTEGER NOT NULL,\n"
        "  in_node_id      INTEGER NOT NULL,\n"
        "  in_port_index   INTEGER NOT NULL,\n"
        "  connection_type INTEGER DEFAULT 0,\n"
        "  weight          REAL DEFAULT 1.0,\n"
        "  FOREIGN KEY(graph_id) REFERENCES GraphDocument(id)\n"
        "    ON UPDATE CASCADE ON DELETE CASCADE,\n"
        "  FOREIGN KEY(graph_id, out_node_id) REFERENCES GraphNode(graph_id, node_id)\n"
        "    ON UPDATE CASCADE ON DELETE CASCADE,\n"
        "  FOREIGN KEY(graph_id, in_node_id)  REFERENCES GraphNode(graph_id, node_id)\n"
        "    ON UPDATE CASCADE ON DELETE CASCADE\n"
        ")");
    if (!q.exec(createGraphConnection)) {
        lastErr = q.lastError();
        ORM_LOG_ERROR(QStringLiteral("Create table GraphConnection failed: %1").arg(lastErr.text()));
    }
    {
        QSqlQuery mq(db);
        if (mq.exec(QStringLiteral("PRAGMA table_info(GraphConnection)"))) {
            QStringList cols;
            while (mq.next())
                cols.append(mq.value(1).toString());
            if (!cols.contains(QStringLiteral("connection_type")))
                mq.exec(QStringLiteral("ALTER TABLE GraphConnection ADD COLUMN connection_type INTEGER DEFAULT 0"));
            if (!cols.contains(QStringLiteral("weight")))
                mq.exec(QStringLiteral("ALTER TABLE GraphConnection ADD COLUMN weight REAL DEFAULT 1.0"));
        }
    }
    //else {
    //    ORM_LOG_INFO(QStringLiteral("Table 'GraphConnection' ready."));
    //}

    // 8) StructureGroup：结构组（与 StructureGroupEntity / GraphDocumentRepositoryOrm 一致）
    const QString createStructureGroup = QStringLiteral(
        "CREATE TABLE IF NOT EXISTS StructureGroup(\n"
        "  id                  TEXT NOT NULL,\n"
        "  graph_id            TEXT NOT NULL,\n"
        "  group_type          INTEGER,\n"
        "  switch_reliability  REAL,\n"
        "  k_value             INTEGER,\n"
        "  n_value             INTEGER,\n"
        "  node_ids            TEXT,\n"
        "  created_at          TEXT,\n"
        "  PRIMARY KEY(id),\n"
        "  FOREIGN KEY(graph_id) REFERENCES GraphDocument(id)\n"
        "    ON UPDATE CASCADE ON DELETE CASCADE\n"
        ")");
    if (!q.exec(createStructureGroup)) {
        lastErr = q.lastError();
        ORM_LOG_ERROR(QStringLiteral("Create table StructureGroup failed: %1").arg(lastErr.text()));
    }

    // 图相关高频查询索引（加速 loadGraphDocument / 按 phase 批量加载）
    const QStringList graphIndexSqls = {
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_graphdocument_phase_task_id ON GraphDocument(phase_task_id)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_graphnode_graph_id ON GraphNode(graph_id)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_graphconnection_graph_id ON GraphConnection(graph_id)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_graphnodeport_node_rowid ON GraphNodePort(node_rowid)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_structuregroup_graph_id ON StructureGroup(graph_id)"),
    };
    for (const QString& idxSql : graphIndexSqls) {
        if (!q.exec(idxSql)) {
            lastErr = q.lastError();
            ORM_LOG_WARN(QStringLiteral("Create graph index failed: %1 — %2").arg(idxSql, lastErr.text()));
        }
    }

    // ReliabilityComponent：组件（归属 ReliabilityModule，支持组件层级）
    {
        const QString createReliabilityComponent = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS ReliabilityComponent(\n"
            "  id                   TEXT NOT NULL,\n"
            "  module_uuid          TEXT NOT NULL,\n"
            "  parent_component_id  TEXT,\n"
            "  name                 TEXT,\n"
            "  category             TEXT,\n"
            "  type                 TEXT,\n"
            "  showId              TEXT,\n"
            "  description          TEXT,\n"
            "  order_in_parent      INTEGER,\n"
            "  working_time_factor  REAL,\n"
            "  PRIMARY KEY(id),\n"
            "  FOREIGN KEY(module_uuid) REFERENCES ReliabilityModule(uuid)\n"
            "    ON UPDATE CASCADE ON DELETE CASCADE,\n"
            "  FOREIGN KEY(parent_component_id) REFERENCES ReliabilityComponent(id)\n"
            "    ON UPDATE CASCADE ON DELETE CASCADE\n"
            ")");
        QSqlQuery q(db);
        if (!q.exec(createReliabilityComponent)) {
            lastErr = q.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table ReliabilityComponent failed: %1").arg(lastErr.text()));
        }
        //else {
        //    ORM_LOG_INFO(QStringLiteral("Table 'ReliabilityComponent' ready."));
        //}
    }
    // 新增：ComponentReliabilityParams 一对一参数表（完整映射 ReliabilityParams）
    {
        const QString createComponentReliabilityParams = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS ComponentReliabilityParams(\n"
            "  component_id        TEXT NOT NULL,\n"
            "  reliability         REAL,\n"
            "  failure_rate        REAL,\n"
            "  mttf                REAL,\n"
            "  mtbf                REAL,\n"
            "  mttr                REAL,\n"
            "  cost                REAL,\n"
            "  weight              REAL,\n"
            "  count               INTEGER,\n"
            "  vote_count          INTEGER,\n"
            "  working_time_factor REAL,\n"
            "  dist_type           INTEGER,\n"
            "  dist_p              REAL,\n"
            "  dist_lo             REAL,\n"
            "  dist_hi             REAL,\n"
            "  dist_mean           REAL,\n"
            "  dist_stddev         REAL,\n"
            "  dist_alpha          REAL,\n"
            "  dist_beta           REAL,\n"
            "  dist_shape_k        REAL,\n"
            "  dist_scale_lambda   REAL,\n"
            "  dist_lambda         REAL,\n"
            "  dist_scale_theta    REAL,\n"
            "  PRIMARY KEY(component_id),\n"
            "  FOREIGN KEY(component_id) REFERENCES ReliabilityComponent(id)\n"
            "    ON UPDATE CASCADE ON DELETE CASCADE\n"
            ")");
        QSqlQuery q(db);
        if (!q.exec(createComponentReliabilityParams)) {
            lastErr = q.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table ComponentReliabilityParams failed: %1").arg(lastErr.text()));
        }
        //else {
        //    ORM_LOG_INFO(QStringLiteral("Table ComponentReliabilityParams ready."));
        //}
    }

    // 新增：ComponentAttributes 组件扩展属性键值表
    {
        const QString createComponentAttributes = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS ComponentAttributes(\n"
            "  id             INTEGER PRIMARY KEY AUTOINCREMENT,\n"
            "  component_id   TEXT NOT NULL,\n"
            "  attr_key       TEXT NOT NULL,\n"
            "  attr_type      TEXT NOT NULL,  -- 'int' | 'double' | 'string'\n"
            "  attr_value     TEXT,\n"
            "  FOREIGN KEY(component_id) REFERENCES ReliabilityComponent(id)\n"
            "    ON UPDATE CASCADE ON DELETE CASCADE,\n"
            "  UNIQUE(component_id, attr_key)\n"
            ")");
        QSqlQuery q(db);
        if (!q.exec(createComponentAttributes)) {
            lastErr = q.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table ComponentAttributes failed: %1").arg(lastErr.text()));
        }
        //else {
        //    ORM_LOG_INFO(QStringLiteral("Table ComponentAttributes ready."));
        //}
    }

    // 兼容：旧版通用参数键值表（如仍需保留，可继续创建）
    {
        const QString createReliabilityParams = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS ReliabilityParams(\n"
            "  param_id        TEXT NOT NULL,\n"
            "  component_id    TEXT NOT NULL,\n"
            "  module_uuid     TEXT NOT NULL,\n"
            "  name            TEXT,\n"
            "  value           TEXT,\n"
            "  unit            TEXT,\n"
            "  data_type       TEXT,\n"
            "  description     TEXT,\n"
            "  enabled         INTEGER,\n"
            "  PRIMARY KEY(param_id),\n"
            "  FOREIGN KEY(component_id) REFERENCES ReliabilityComponent(id)\n"
            "    ON UPDATE CASCADE ON DELETE CASCADE,\n"
            "  FOREIGN KEY(module_uuid) REFERENCES ReliabilityModule(uuid)\n"
            "    ON UPDATE CASCADE ON DELETE CASCADE\n"
            ")");
        QSqlQuery q(db);
        if (!q.exec(createReliabilityParams)) {
            lastErr = q.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table ReliabilityParams failed: %1").arg(lastErr.text()));
        }
        //else {
        //    ORM_LOG_INFO(QStringLiteral("Table ReliabilityParams ready."));
        //}
    }

    // ---------------- FMEA 故障树表（先父表 event，再 effect/control 子表） ----------------
    // 5) fmea_failure_event：故障事件（树形，parentId 自引用）
    {
        const QString createFmeaFailureEvent = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS fmea_failure_event(\n"
            "  id                TEXT NOT NULL,\n"
            "  description       TEXT,\n"
            "  owner             TEXT,\n"
            "  type              INTEGER,\n"
            "  phaseNumber       INTEGER,\n"
            "  parentId          TEXT,\n"
            "  gateType          INTEGER,\n"
            "  kValue            INTEGER,\n"
            "  lambda            REAL,\n"
            "  alpha             REAL DEFAULT 1,\n"
            "  beta              REAL DEFAULT 1,\n"
            "  missionTime       REAL,\n"
            "  probability       REAL,\n"
            "  severity          INTEGER,\n"
            "  occurrence        INTEGER,\n"
            "  detection         INTEGER,\n"
            "  ap                TEXT,\n"
            "  riskPriority      INTEGER,\n"
            "  createdBy         TEXT,\n"
            "  createdAt         TEXT,\n"
            "  lastModifiedBy    TEXT,\n"
            "  lastModifiedAt    TEXT,\n"
            "  revision          TEXT,\n"
            "  bindingRole       TEXT,\n"
            "  linkedFmId        TEXT,\n"
            "  PRIMARY KEY(id),\n"
            "  FOREIGN KEY(parentId) REFERENCES fmea_failure_event(id)\n"
            "    ON UPDATE CASCADE ON DELETE CASCADE\n"
            ")");
        QSqlQuery q(db);
        if (!q.exec(createFmeaFailureEvent)) {
            lastErr = q.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table fmea_failure_event failed: %1").arg(lastErr.text()));
        } else {
            if (q.exec(QStringLiteral("PRAGMA table_info(fmea_failure_event)"))) {
                QStringList cols;
                while (q.next())
                    cols.append(q.value(1).toString());
                if (!cols.contains(QStringLiteral("phaseNumber")))
                    q.exec(QStringLiteral("ALTER TABLE fmea_failure_event ADD COLUMN phaseNumber INTEGER DEFAULT -1"));
                if (!cols.contains(QStringLiteral("bindingRole")))
                    q.exec(QStringLiteral("ALTER TABLE fmea_failure_event ADD COLUMN bindingRole TEXT"));
                if (!cols.contains(QStringLiteral("linkedFmId")))
                    q.exec(QStringLiteral("ALTER TABLE fmea_failure_event ADD COLUMN linkedFmId TEXT"));
                if (!cols.contains(QStringLiteral("alpha")))
                    q.exec(QStringLiteral("ALTER TABLE fmea_failure_event ADD COLUMN alpha REAL DEFAULT 1"));
                if (!cols.contains(QStringLiteral("beta")))
                    q.exec(QStringLiteral("ALTER TABLE fmea_failure_event ADD COLUMN beta REAL DEFAULT 1"));
                // 与 OrmFMEA::FailureEventEntity / AutoOrm 列名一致（camelCase）
                const QStringList kFmeaEventExtraCols = {
                    QStringLiteral("failureModeCode"),
                    QStringLiteral("ccfGroupId"),
                    QStringLiteral("ccfParentId"),
                    QStringLiteral("ccfBeta"),
                    QStringLiteral("ccfMemberCount"),
                    QStringLiteral("ccgGroupId"),
                    QStringLiteral("commonCauseGroupId"),
                    QStringLiteral("fmeaPrecondition"),
                    QStringLiteral("fmeaDynamicDependency"),
                    QStringLiteral("processCharacteristic"),
                    QStringLiteral("productCharacteristic"),
                    QStringLiteral("specialCharacteristicClass"),
                };
                for (const QString& c : kFmeaEventExtraCols) {
                    if (!cols.contains(c))
                        q.exec(QStringLiteral("ALTER TABLE fmea_failure_event ADD COLUMN %1 TEXT").arg(c));
                }
                // 旧版 snake_case 列保留；新写入走 processCharacteristic 等
                if (!cols.contains(QStringLiteral("process_characteristic")))
                    q.exec(QStringLiteral("ALTER TABLE fmea_failure_event ADD COLUMN process_characteristic TEXT"));
                if (!cols.contains(QStringLiteral("product_characteristic")))
                    q.exec(QStringLiteral("ALTER TABLE fmea_failure_event ADD COLUMN product_characteristic TEXT"));
                if (!cols.contains(QStringLiteral("special_characteristic_class")))
                    q.exec(QStringLiteral("ALTER TABLE fmea_failure_event ADD COLUMN special_characteristic_class TEXT"));
                if (!cols.contains(QStringLiteral("probLevel")))
                    q.exec(QStringLiteral("ALTER TABLE fmea_failure_event ADD COLUMN probLevel TEXT"));
                if (!cols.contains(QStringLiteral("riskIndex")))
                    q.exec(QStringLiteral("ALTER TABLE fmea_failure_event ADD COLUMN riskIndex INTEGER DEFAULT 0"));
            }
        }
    }
    // 6) fmea_failure_effect：故障影响（多对一 event）
    {
        const QString createFmeaFailureEffect = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS fmea_failure_effect(\n"
            "  id                 TEXT NOT NULL,\n"
            "  eventId            TEXT NOT NULL,\n"
            "  description        TEXT,\n"
            "  targetNode         TEXT,\n"
            "  localEffect        TEXT,\n"
            "  cascadingEffect    TEXT,\n"
            "  finalEffect        TEXT,\n"
            "  localSeverity      INTEGER,\n"
            "  cascadingSeverity  INTEGER,\n"
            "  severity           INTEGER,\n"
            "  severityRationale  TEXT,\n"
            "  createdBy          TEXT,\n"
            "  createdAt          TEXT,\n"
            "  lastModifiedBy     TEXT,\n"
            "  lastModifiedAt     TEXT,\n"
            "  PRIMARY KEY(id),\n"
            "  FOREIGN KEY(eventId) REFERENCES fmea_failure_event(id)\n"
            "    ON UPDATE CASCADE ON DELETE CASCADE\n"
            ")");
        QSqlQuery q(db);
        if (!q.exec(createFmeaFailureEffect)) {
            lastErr = q.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table fmea_failure_effect failed: %1").arg(lastErr.text()));
        } else {
            // 迁移：旧表可能缺少 localEffect/cascadingEffect/finalEffect，按需添加
            if (q.exec(QStringLiteral("PRAGMA table_info(fmea_failure_effect)"))) {
                QStringList cols;
                while (q.next())
                    cols.append(q.value(1).toString());
                if (!cols.contains(QStringLiteral("localEffect"))) {
                    q.exec(QStringLiteral("ALTER TABLE fmea_failure_effect ADD COLUMN localEffect TEXT"));
                    q.exec(QStringLiteral("ALTER TABLE fmea_failure_effect ADD COLUMN cascadingEffect TEXT"));
                    q.exec(QStringLiteral("ALTER TABLE fmea_failure_effect ADD COLUMN finalEffect TEXT"));
                }
                if (!cols.contains(QStringLiteral("localSeverity")))
                    q.exec(QStringLiteral("ALTER TABLE fmea_failure_effect ADD COLUMN localSeverity INTEGER"));
                if (!cols.contains(QStringLiteral("cascadingSeverity")))
                    q.exec(QStringLiteral("ALTER TABLE fmea_failure_effect ADD COLUMN cascadingSeverity INTEGER"));
            }
        }
    }
    // 7) fmea_control：与 OrmFMEA::ControlEntity / FMEA.h::Control 列一致
    {
        const QString createFmeaControl = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS fmea_control(\n"
            "  id                    TEXT NOT NULL PRIMARY KEY,\n"
            "  eventId               TEXT NOT NULL,\n"
            "  description           TEXT,\n"
            "  type                  INTEGER,\n"
            "  detection             INTEGER,\n"
            "  detectionRationale    TEXT,\n"
            "  coverage              REAL,\n"
            "  method                INTEGER,\n"
            "  detectionFrequency    TEXT,\n"
            "  isAutomated           INTEGER,\n"
            "  owner                 TEXT,\n"
            "  dueDate               TEXT,\n"
            "  status                TEXT,\n"
            "  effectiveness         TEXT,\n"
            "  createdBy             TEXT,\n"
            "  createdAt             TEXT,\n"
            "  lastModifiedBy        TEXT,\n"
            "  lastModifiedAt        TEXT,\n"
            "  FOREIGN KEY(eventId) REFERENCES fmea_failure_event(id)\n"
            "    ON UPDATE CASCADE ON DELETE CASCADE\n"
            ")");
        QSqlQuery q(db);
        if (!q.exec(createFmeaControl)) {
            lastErr = q.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table fmea_control failed: %1").arg(lastErr.text()));
        }
        if (q.exec(QStringLiteral("PRAGMA table_info(fmea_control)"))) {
            QStringList cols;
            while (q.next())
                cols.append(q.value(1).toString());
            if (!cols.isEmpty()) {
                if (cols.contains(QStringLiteral("project_uuid")) || cols.contains(QStringLiteral("file_path"))) {
                    q.exec(QStringLiteral("DROP TABLE IF EXISTS fmea_control"));
                    if (!q.exec(createFmeaControl)) {
                        lastErr = q.lastError();
                        ORM_LOG_ERROR(QStringLiteral("Recreate fmea_control after bad schema failed: %1")
                                          .arg(lastErr.text()));
                    }
                } else {
                    if (!cols.contains(QStringLiteral("effectiveness"))) {
                        if (cols.contains(QStringLiteral("note")))
                            q.exec(QStringLiteral("ALTER TABLE fmea_control RENAME COLUMN note TO effectiveness"));
                        else
                            q.exec(QStringLiteral("ALTER TABLE fmea_control ADD COLUMN effectiveness TEXT"));
                    }
                    if (!cols.contains(QStringLiteral("createdBy")))
                        q.exec(QStringLiteral("ALTER TABLE fmea_control ADD COLUMN createdBy TEXT"));
                    if (!cols.contains(QStringLiteral("createdAt")))
                        q.exec(QStringLiteral("ALTER TABLE fmea_control ADD COLUMN createdAt TEXT"));
                    if (!cols.contains(QStringLiteral("lastModifiedBy")))
                        q.exec(QStringLiteral("ALTER TABLE fmea_control ADD COLUMN lastModifiedBy TEXT"));
                    if (!cols.contains(QStringLiteral("lastModifiedAt")))
                        q.exec(QStringLiteral("ALTER TABLE fmea_control ADD COLUMN lastModifiedAt TEXT"));
                }
            }
        }
    }

    // 寿命试验计划/剖面/数据集（方案一：按 Core 类型 JSON 存列）
    {
        const QString createLifeTestPlans = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS LifeTestPlans(\n"
            "  uuid          TEXT NOT NULL,\n"
            "  projectId     TEXT,\n"
            "  moduleUuid    TEXT,\n"
            "  missionId     TEXT,\n"
            "  phaseTaskId   TEXT,\n"
            "  planPayload   TEXT,\n"
            "  createTime    TEXT,\n"
            "  PRIMARY KEY(uuid)\n"
            ")");
        QSqlQuery q1(db);
        if (!q1.exec(createLifeTestPlans)) {
            lastErr = q1.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table LifeTestPlans failed: %1").arg(lastErr.text()));
        }
    }
    {
        const QString createLifeTestProfiles = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS LifeTestProfiles(\n"
            "  uuid          TEXT NOT NULL,\n"
            "  projectId     TEXT,\n"
            "  moduleUuid    TEXT,\n"
            "  missionId     TEXT,\n"
            "  phaseTaskId   TEXT,\n"
            "  profilePayload TEXT,\n"
            "  createTime    TEXT,\n"
            "  PRIMARY KEY(uuid)\n"
            ")");
        QSqlQuery q2(db);
        if (!q2.exec(createLifeTestProfiles)) {
            lastErr = q2.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table LifeTestProfiles failed: %1").arg(lastErr.text()));
        }
    }
    {
        const QString createLifeTestDataSets = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS LifeTestDataSets(\n"
            "  uuid           TEXT NOT NULL,\n"
            "  projectId      TEXT,\n"
            "  moduleUuid     TEXT,\n"
            "  missionId      TEXT,\n"
            "  phaseTaskId    TEXT,\n"
            "  dataSetPayload TEXT,\n"
            "  createTime     TEXT,\n"
            "  PRIMARY KEY(uuid)\n"
            ")");
        QSqlQuery q3(db);
        if (!q3.exec(createLifeTestDataSets)) {
            lastErr = q3.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table LifeTestDataSets failed: %1").arg(lastErr.text()));
        }
    }

    // 可靠性增长试验计划/数据集（结构仿 LifeTestPlans/LifeTestDataSets，payload 为 JSON）
    {
        const QString createGrowthTestPlans = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS GrowthTestPlans(\n"
            "  uuid          TEXT NOT NULL,\n"
            "  projectId     TEXT,\n"
            "  moduleUuid    TEXT,\n"
            "  missionId     TEXT,\n"
            "  phaseTaskId   TEXT,\n"
            "  planPayload   TEXT,\n"
            "  createTime    TEXT,\n"
            "  PRIMARY KEY(uuid)\n"
            ")");
        QSqlQuery qg1(db);
        if (!qg1.exec(createGrowthTestPlans)) {
            lastErr = qg1.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table GrowthTestPlans failed: %1").arg(lastErr.text()));
        }
    }
    // 退化试验计划（与寿命/增长并列科目；payload 为 JSON）
    {
        const QString createDegradationTestPlans = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS DegradationTestPlans(\n"
            "  uuid          TEXT NOT NULL,\n"
            "  projectId     TEXT,\n"
            "  moduleUuid    TEXT,\n"
            "  missionId     TEXT,\n"
            "  phaseTaskId   TEXT,\n"
            "  planPayload   TEXT,\n"
            "  createTime    TEXT,\n"
            "  PRIMARY KEY(uuid)\n"
            ")");
        QSqlQuery qd1(db);
        if (!qd1.exec(createDegradationTestPlans)) {
            lastErr = qd1.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table DegradationTestPlans failed: %1").arg(lastErr.text()));
        }
    }
    {
        const QString createGrowthTestDataSets = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS GrowthTestDataSets(\n"
            "  uuid           TEXT NOT NULL,\n"
            "  projectId      TEXT,\n"
            "  moduleUuid     TEXT,\n"
            "  missionId      TEXT,\n"
            "  phaseTaskId    TEXT,\n"
            "  dataSetPayload TEXT,\n"
            "  createTime     TEXT,\n"
            "  PRIMARY KEY(uuid)\n"
            ")");
        QSqlQuery qg2(db);
        if (!qg2.exec(createGrowthTestDataSets)) {
            lastErr = qg2.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table GrowthTestDataSets failed: %1").arg(lastErr.text()));
        }
    }
    // 评估试验过程状态（与 LifeTestPlans/GrowthTestPlans 的 uuid 对应）
    {
        const QString createTrialWorkflow = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS TrialWorkflowState(\n"
            "  uuid          TEXT NOT NULL,\n"
            "  projectId     TEXT,\n"
            "  trialKind     TEXT,\n"
            "  status        TEXT,\n"
            "  updatedTime   TEXT,\n"
            "  PRIMARY KEY(uuid)\n"
            ")");
        QSqlQuery qw(db);
        if (!qw.exec(createTrialWorkflow)) {
            lastErr = qw.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table TrialWorkflowState failed: %1").arg(lastErr.text()));
        }
    }

    // 版本表（方案 A）：计划/数据集多版本留存，表结构不改主表
    {
        const QString createLifeTestPlanVersions = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS LifeTestPlanVersions(\n"
            "  id            INTEGER PRIMARY KEY AUTOINCREMENT,\n"
            "  source_uuid   TEXT NOT NULL,\n"
            "  projectId     TEXT,\n"
            "  moduleUuid    TEXT,\n"
            "  missionId     TEXT,\n"
            "  phaseTaskId   TEXT,\n"
            "  planPayload   TEXT,\n"
            "  createTime    TEXT\n"
            ")");
        QSqlQuery qv1(db);
        if (!qv1.exec(createLifeTestPlanVersions)) {
            lastErr = qv1.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table LifeTestPlanVersions failed: %1").arg(lastErr.text()));
        }
    }
    {
        const QString createLifeTestDataSetVersions = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS LifeTestDataSetVersions(\n"
            "  id             INTEGER PRIMARY KEY AUTOINCREMENT,\n"
            "  source_uuid    TEXT NOT NULL,\n"
            "  projectId     TEXT,\n"
            "  moduleUuid    TEXT,\n"
            "  missionId     TEXT,\n"
            "  phaseTaskId    TEXT,\n"
            "  dataSetPayload TEXT,\n"
            "  createTime    TEXT\n"
            ")");
        QSqlQuery qv2(db);
        if (!qv2.exec(createLifeTestDataSetVersions)) {
            lastErr = qv2.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table LifeTestDataSetVersions failed: %1").arg(lastErr.text()));
        }
    }
    {
        const QString createGrowthTestPlanVersions = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS GrowthTestPlanVersions(\n"
            "  id            INTEGER PRIMARY KEY AUTOINCREMENT,\n"
            "  source_uuid   TEXT NOT NULL,\n"
            "  projectId     TEXT,\n"
            "  moduleUuid    TEXT,\n"
            "  missionId     TEXT,\n"
            "  phaseTaskId   TEXT,\n"
            "  planPayload   TEXT,\n"
            "  createTime    TEXT\n"
            ")");
        QSqlQuery qv3(db);
        if (!qv3.exec(createGrowthTestPlanVersions)) {
            lastErr = qv3.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table GrowthTestPlanVersions failed: %1").arg(lastErr.text()));
        }
    }
    {
        const QString createGrowthTestDataSetVersions = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS GrowthTestDataSetVersions(\n"
            "  id             INTEGER PRIMARY KEY AUTOINCREMENT,\n"
            "  source_uuid    TEXT NOT NULL,\n"
            "  projectId     TEXT,\n"
            "  moduleUuid    TEXT,\n"
            "  missionId     TEXT,\n"
            "  phaseTaskId    TEXT,\n"
            "  dataSetPayload TEXT,\n"
            "  createTime    TEXT\n"
            ")");
        QSqlQuery qv4(db);
        if (!qv4.exec(createGrowthTestDataSetVersions)) {
            lastErr = qv4.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table GrowthTestDataSetVersions failed: %1").arg(lastErr.text()));
        }
    }

    // 方案 B：数据版本与参数版本映射（校核可追溯性）
    {
        const QString createCalibrationVersionMapping = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS CalibrationVersionMapping(\n"
            "  id                      INTEGER PRIMARY KEY AUTOINCREMENT,\n"
            "  project_uuid            TEXT NOT NULL,\n"
            "  calibration_time_iso    TEXT,\n"
            "  data_kind               TEXT NOT NULL,\n"
            "  data_source_uuid        TEXT NOT NULL,\n"
            "  data_version_extra      TEXT,\n"
            "  parameter_snapshot_payload TEXT,\n"
            "  create_time             TEXT\n"
            ")");
        QSqlQuery qb(db);
        if (!qb.exec(createCalibrationVersionMapping)) {
            lastErr = qb.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table CalibrationVersionMapping failed: %1").arg(lastErr.text()));
        }
    }

    // 分配指标：项目下指标体系场景与 AHP 矩阵（TreeBuildModelPlugin）
    {
        const QString createAllocationIndicator = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS allocation_indicator(\n"
            "  project_uuid    TEXT NOT NULL,\n"
            "  context_key    TEXT NOT NULL DEFAULT '',\n"
            "  label_text     TEXT,\n"
            "  ahp_matrix_json TEXT,\n"
            "  scene_json     TEXT,\n"
            "  updated_at     TEXT,\n"
            "  PRIMARY KEY(project_uuid, context_key),\n"
            "  FOREIGN KEY(project_uuid) REFERENCES project_info(project_uuid)\n"
            "    ON UPDATE CASCADE ON DELETE CASCADE\n"
            ")");
        QSqlQuery qa(db);
        if (!qa.exec(createAllocationIndicator)) {
            lastErr = qa.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table allocation_indicator failed: %1").arg(lastErr.text()));
        }
    }

    // FMEA KPI 快照历史（阶段/任务分析等落库，可审计、趋势图数据源）
    {
        const QString createFmeaKpiSnapshot = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS fmea_kpi_snapshot(\n"
            "  id                   TEXT NOT NULL PRIMARY KEY,\n"
            "  project_uuid         TEXT NOT NULL,\n"
            "  analysis_kind        TEXT NOT NULL,\n"
            "  mission_phase_index  INTEGER DEFAULT -1,\n"
            "  created_at           TEXT NOT NULL,\n"
            "  count_h              INTEGER DEFAULT 0,\n"
            "  count_m              INTEGER DEFAULT 0,\n"
            "  count_l              INTEGER DEFAULT 0,\n"
            "  count_h_done         INTEGER DEFAULT 0,\n"
            "  so_points_json       TEXT,\n"
            "  importance_rows_json TEXT,\n"
            "  schema_version       INTEGER DEFAULT 1,\n"
            "  FOREIGN KEY(project_uuid) REFERENCES project_info(project_uuid)\n"
            "    ON UPDATE CASCADE ON DELETE CASCADE\n"
            ")");
        QSqlQuery qk(db);
        if (!qk.exec(createFmeaKpiSnapshot)) {
            lastErr = qk.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table fmea_kpi_snapshot failed: %1").arg(lastErr.text()));
        } else {
            qk.exec(QStringLiteral(
                "CREATE INDEX IF NOT EXISTS idx_fmea_kpi_snapshot_proj_time ON fmea_kpi_snapshot(project_uuid, created_at)"));
            if (qk.exec(QStringLiteral("PRAGMA table_info(fmea_kpi_snapshot)"))) {
                QStringList cols;
                while (qk.next())
                    cols.append(qk.value(1).toString());
                if (!cols.contains(QStringLiteral("importance_rows_json")))
                    qk.exec(QStringLiteral("ALTER TABLE fmea_kpi_snapshot ADD COLUMN importance_rows_json TEXT"));
            }
        }
    }

    // 最小割集主表（主键：id）
    {
        const QString createMinimalCutSet = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS MinimalCutSet(\n"
            "  id                   TEXT NOT NULL PRIMARY KEY,\n"
            "  name                 TEXT,\n"
            "  rbd_model_id         TEXT,\n"
            "  phase_task_id        TEXT,\n"
            "  version_tag          TEXT,\n"
            "  order_num            INTEGER DEFAULT 0,\n"
            "  probability          REAL DEFAULT 0,\n"
            "  importance_metrics   TEXT,\n"
            "  failure_mode_ids     TEXT,\n"
            "  maintenance_task_ids TEXT,\n"
            "  is_valid             INTEGER DEFAULT 1,\n"
            "  created_at_iso      TEXT,\n"
            "  updated_at_iso       TEXT\n"
            ")");
        QSqlQuery qmcs(db);
        if (!qmcs.exec(createMinimalCutSet)) {
            lastErr = qmcs.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table MinimalCutSet failed: %1").arg(lastErr.text()));
        }
    }

    // 最小割集-节点关联表（多对多）
    {
        const QString createMinimalCutSetNode = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS MinimalCutSetNode(\n"
            "  rowid_internal INTEGER PRIMARY KEY AUTOINCREMENT,\n"
            "  cut_set_id     TEXT NOT NULL,\n"
            "  node_uuid      TEXT NOT NULL,\n"
            "  sort_order     INTEGER DEFAULT 0\n"
            ")");
        QSqlQuery qmcsn(db);
        if (!qmcsn.exec(createMinimalCutSetNode)) {
            lastErr = qmcsn.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table MinimalCutSetNode failed: %1").arg(lastErr.text()));
        }
    }

    // FMEA 模板规则表
    {
        const QString createFmeaTemplateRule = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS fmea_template_rule(\n"
            "  id               TEXT NOT NULL PRIMARY KEY,\n"
            "  template_name    TEXT,\n"
            "  source_field     TEXT,\n"
            "  group_name       TEXT,\n"
            "  role             INTEGER DEFAULT 0,\n"
            "  level            INTEGER DEFAULT 0,\n"
            "  group_key        INTEGER DEFAULT 0,\n"
            "  enabled          INTEGER DEFAULT 1,\n"
            "  comment          TEXT,\n"
            "  semantic_label   TEXT\n"
            ")");
        QSqlQuery qftr(db);
        if (!qftr.exec(createFmeaTemplateRule)) {
            lastErr = qftr.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table fmea_template_rule failed: %1").arg(lastErr.text()));
        } else if (qftr.exec(QStringLiteral("PRAGMA table_info(fmea_template_rule)"))) {
            QStringList cols;
            while (qftr.next())
                cols.append(qftr.value(1).toString());
            if (!cols.contains(QStringLiteral("semantic_label")))
                qftr.exec(QStringLiteral("ALTER TABLE fmea_template_rule ADD COLUMN semantic_label TEXT"));
        }
    }

    // 任务准则表（用于任务剖面评估）
    {
        const QString createMissionCriterion = QStringLiteral(
            "CREATE TABLE IF NOT EXISTS mission_criterion(\n"
            "  id               TEXT NOT NULL PRIMARY KEY,\n"
            "  target_node_uuid TEXT,\n"
            "  phase_ids_json   TEXT,\n"
            "  metric_id        TEXT,\n"
            "  op               INTEGER DEFAULT 0,\n"
            "  threshold        REAL DEFAULT 0,\n"
            "  enabled          INTEGER DEFAULT 1\n"
            ")");
        QSqlQuery qmc(db);
        if (!qmc.exec(createMissionCriterion)) {
            lastErr = qmc.lastError();
            ORM_LOG_ERROR(QStringLiteral("Create table mission_criterion failed: %1").arg(lastErr.text()));
        }
    }

    // 标准件库已迁至独立文件 componentLib.db（ComponentLibDb），工程库不再建 component_library。
}
} // namespace

bool OrmManager::ensureEmptyProjectTemplateFile(const QString& filePath)
{
    const QString absPath = QFileInfo(filePath).absoluteFilePath();
    if (absPath.isEmpty())
        return false;

    if (QFileInfo::exists(absPath)) {
        const qint64 sz = QFileInfo(absPath).size();
        if (sz > 512)
            return true;
        QFile::remove(absPath);
    }

    const QString tmpPath = absPath + QStringLiteral(".tmp_build");
    QFile::remove(tmpPath);

    const QString conn = QStringLiteral("orm_tpl_%1").arg(
        reinterpret_cast<quintptr>(QThread::currentThreadId()), 0, 16);
    if (QSqlDatabase::contains(conn)) {
        {
            QSqlDatabase old = QSqlDatabase::database(conn);
            if (old.isOpen())
                old.close();
        }
        QSqlDatabase::removeDatabase(conn);
    }

    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
        db.setDatabaseName(tmpPath);
        if (!db.open()) {
            ORM_LOG_ERROR(QStringLiteral("ensureEmptyProjectTemplateFile: open temp failed: %1")
                              .arg(db.lastError().text()));
            QSqlDatabase::removeDatabase(conn);
            return false;
        }
        QSqlError lastErr;
        initializeReliabilityLabSqliteSchema(db, lastErr);
        db.close();
    }
    QSqlDatabase::removeDatabase(conn);

    if (!QFile::rename(tmpPath, absPath)) {
        ORM_LOG_ERROR(QStringLiteral("ensureEmptyProjectTemplateFile: rename failed: %1 -> %2")
                          .arg(tmpPath, absPath));
        QFile::remove(tmpPath);
        return false;
    }
    return QFileInfo::exists(absPath);
}

// 关闭当前连接：回滚未提交事务并移除 Qt 连接
void OrmManager::close()
{
    if (!m_db.isValid()) {
        return;
    }

    QString connName = m_db.connectionName();
    if (m_db.isOpen()) {
        if (m_inTransaction)
        {
            m_db.rollback();
        }
        m_db.close();
    }

    // 清空连接并移除 Qt 中注册的连接名
    m_db = QSqlDatabase(); 
    if (!connName.isEmpty() && QSqlDatabase::contains(connName)) {
        QSqlDatabase::removeDatabase(connName);
    }

    // 重置内部状态
    m_connName.clear();
    m_dbFilePath.clear();
    m_lastError = QSqlError();
    m_inTransaction = false;

    ORM_LOG_INFO(QStringLiteral("OrmManager::close: connection '%1' closed").arg(connName));
}

// 状态查询：是否已打开
bool OrmManager::isOpen() const
{
    return m_db.isValid() && m_db.isOpen();
}

// 返回当前数据库连接
QSqlDatabase OrmManager::database() const
{
    return m_db;
}

// 最近错误：若没有缓存错误则从连接获取
QSqlError OrmManager::lastError() const
{
    if (!m_lastError.isValid() && m_db.isValid())
        return m_db.lastError();
    return m_lastError;
}

// 最近错误文本描述
QString OrmManager::lastErrorText() const
{
    const auto err = lastError();
    return err.isValid() ? err.text() : QString();
}

// 通用保存：委托给 OrmRepository 完成对象到表的映射与持久化
bool OrmManager::save(const QObject* obj,
                      const QString& tableName,
                      const QString& primaryKey)
{
    if (!isOpen()) {
        m_lastError = QSqlError(QString(),
                                QStringLiteral("database is not open"),
                                QSqlError::ConnectionError);
        ORM_LOG_ERROR(QStringLiteral("OrmManager::save failed: database is not open"));
        return false;
    }

    OrmRepository repo(m_db);
    const bool ok = repo.save(obj, tableName, primaryKey);
    if (!ok) {
        m_lastError = m_db.lastError();
        ORM_LOG_ERROR(QStringLiteral("OrmManager::save failed: %1")
                          .arg(m_lastError.text()));
    }
    return ok;
}

// 主键查询：返回一条记录的字段映射
QVariantMap OrmManager::findById(const QString& tableName,
                                 const QString& primaryKey,
                                 const QVariant& id) const
{
    if (!isOpen()) {
        const_cast<OrmManager*>(this)->m_lastError =
            QSqlError(QString(),
                      QStringLiteral("database is not open"),
                      QSqlError::ConnectionError);
        ORM_LOG_ERROR(QStringLiteral("OrmManager::findById failed: database is not open"));
        return {};
    }

    OrmRepository repo(m_db);
    auto ret = repo.findById(tableName, primaryKey, id);
    if (ret.isEmpty()) {
        const_cast<OrmManager*>(this)->m_lastError = m_db.lastError();
        if (m_lastError.isValid()) {
            ORM_LOG_WARN(QStringLiteral("OrmManager::findById returned empty: %1")
                             .arg(m_lastError.text()));
        }
    }
    return ret;
}

// 主键删除：返回删除结果
bool OrmManager::removeById(const QString& tableName,
                            const QString& primaryKey,
                            const QVariant& id)
{
    if (!isOpen()) {
        m_lastError = QSqlError(QString(),
                                QStringLiteral("database is not open"),
                                QSqlError::ConnectionError);
        ORM_LOG_ERROR(QStringLiteral("OrmManager::removeById failed: database is not open"));
        return false;
    }

    OrmRepository repo(m_db);
    const bool ok = repo.removeById(tableName, primaryKey, id);
    if (!ok) {
        m_lastError = m_db.lastError();
        ORM_LOG_ERROR(QStringLiteral("OrmManager::removeById failed: %1")
                          .arg(m_lastError.text()));
    }
    return ok;
}

// 列表查询：可选 where / orderBy 条件
QList<QVariantMap> OrmManager::list(const QString& tableName,
                                    const QString& where,
                                    const QString& orderBy) const
{
    if (!isOpen()) {
        const_cast<OrmManager*>(this)->m_lastError =
            QSqlError(QString(),
                      QStringLiteral("database is not open"),
                      QSqlError::ConnectionError);
        ORM_LOG_ERROR(QStringLiteral("OrmManager::list failed: database is not open"));
        return {};
    }

    OrmRepository repo(m_db);
    auto ret = repo.list(tableName, where, orderBy);
    if (ret.isEmpty()) {
        const_cast<OrmManager*>(this)->m_lastError = m_db.lastError();
        if (m_lastError.isValid()) {
            ORM_LOG_WARN(QStringLiteral("OrmManager::list returned empty: %1")
                             .arg(m_lastError.text()));
        }
    }
    return ret;
}

// 事务开始：重复调用会警告但返回 true
bool OrmManager::beginTransaction()
{
    if (!m_db.isOpen()) {
        m_lastError = QSqlError(QString(),
                                QStringLiteral("database is not open"),
                                QSqlError::ConnectionError);
        ORM_LOG_ERROR(QStringLiteral("OrmManager::beginTransaction failed: database is not open"));
        return false;
    }

    if (m_inTransaction) {
        ORM_LOG_WARN(QStringLiteral("OrmManager::beginTransaction: already in transaction"));
        return true;
    }

    const bool ok = m_db.transaction();
    if (!ok) {
        m_lastError = m_db.lastError();
        ORM_LOG_ERROR(QStringLiteral("OrmManager::beginTransaction failed: %1")
                          .arg(m_lastError.text()));
    } else {
        m_inTransaction = true;
    }
    return ok;
}

// 事务提交：未在事务中也返回 true，但记录警告
bool OrmManager::commit()
{
    if (!m_db.isOpen()) {
        m_lastError = QSqlError(QString(),
                                QStringLiteral("database is not open"),
                                QSqlError::ConnectionError);
        ORM_LOG_ERROR(QStringLiteral("OrmManager::commit failed: database is not open"));
        return false;
    }

    if (!m_inTransaction) {
        ORM_LOG_WARN(QStringLiteral("OrmManager::commit called without active transaction"));
        return true;
    }

    const bool ok = m_db.commit();
    if (!ok) {
        m_lastError = m_db.lastError();
        ORM_LOG_ERROR(QStringLiteral("OrmManager::commit failed: %1")
                          .arg(m_lastError.text()));
    }
    m_inTransaction = false;
    return ok;
}

// 事务回滚：未在事务中也返回 true，但记录警告
bool OrmManager::rollback()
{
    if (!m_db.isOpen()) {
        m_lastError = QSqlError(QString(),
                                QStringLiteral("database is not open"),
                                QSqlError::ConnectionError);
        ORM_LOG_ERROR(QStringLiteral("OrmManager::rollback failed: database is not open"));
        return false;
    }

    if (!m_inTransaction) {
        ORM_LOG_WARN(QStringLiteral("OrmManager::rollback called without active transaction"));
        return true;
    }

    const bool ok = m_db.rollback();
    if (!ok) {
        m_lastError = m_db.lastError();
        ORM_LOG_ERROR(QStringLiteral("OrmManager::rollback failed: %1")
                          .arg(m_lastError.text()));
    }
    m_inTransaction = false;
    return ok;
}

// 原始非查询执行：返回影响行数，失败时返回 -1
int OrmManager::executeNonQuery(const QString& sql)
{
    if (!isOpen()) {
        m_lastError = QSqlError(QString(),
                                QStringLiteral("database is not open"),
                                QSqlError::ConnectionError);
        ORM_LOG_ERROR(QStringLiteral("OrmManager::executeNonQuery failed: database is not open"));
        return -1;
    }

    QSqlQuery query(database());
    if (!query.exec(sql)) {
        m_lastError = query.lastError();
        ORM_LOG_ERROR(QStringLiteral("OrmManager::executeNonQuery SQL error: %1; sql=%2")
                          .arg(m_lastError.text(), sql));
        return -1;
    }
    const int rows = query.numRowsAffected();
    //ORM_LOG_INFO(QStringLiteral("OrmManager::executeNonQuery success, affected rows: %1").arg(rows));
    return rows;
}

// 示例：保存 FaultMode 聚合（按需扩展域对象映射，当前仅保存 FaultModeEntity）
//bool OrmManager::saveFaultModeAggregate(QSqlDatabase db,
//    const ReliabilityModule& module,
//    const FaultMode& faultMode)
//{
//    if (!db.isValid() || !db.isOpen())
//        return false;
//
//    OrmRepository repo(db);
//
//    const QString moduleUuid = QString::fromUtf8(module.getUuid());
//    const QString faultModeId = QString::fromUtf8(faultMode.getId());
//
//    // 1) 保存 FaultMode
//    {
//        std::unique_ptr<FaultModeEntity> fmEntity(
//            FaultModeEntity::fromDomain(faultMode, module.getUuid())
//        );
//        if (!repo.save(fmEntity.get(),
//            QStringLiteral("FaultMode"),
//            QStringLiteral("id"))) {
//            return false;
//        }
//    }
//
//    // 2~5) RPN/causes/effects/actions 映射保存示例暂留（根据域对象接口完善）
//    // 详见注释中预留代码段
//
//    return true;
//}

bool OrmManager::deleteAllReliabilityModules()
{
    // 1) 验证连接
    if (!isOpen()) {
        ORM_LOG_ERROR("OrmManager::deleteAllReliabilityModules: database is not open.");
        return false;
    }
    QSqlDatabase db = database();
    if (!db.isValid()) {
        ORM_LOG_ERROR("OrmManager::deleteAllReliabilityModules: invalid database handle.");
        return false;
    }

    resetSqliteSessionState(m_db, m_inTransaction);

    // 2) 开启事务并启用外键约束
    QSqlQuery q(db);
    if (!q.exec("PRAGMA foreign_keys = ON;")) {
        ORM_LOG_WARN(QString("OrmManager::deleteAllReliabilityModules: enable foreign_keys failed: %1")
            .arg(q.lastError().text()));
    }
    if (!beginTransaction()) {
        ORM_LOG_ERROR("OrmManager::deleteAllReliabilityModules: beginTransaction failed.");
        resetSqliteSessionState(m_db, m_inTransaction);
        return false;
    }

    auto execOrRollback = [&](const QString& sql) -> bool {
        int affected = executeNonQuery(sql);
        if (affected < 0) {
            const QString err = lastErrorText();
            if (isIgnorableSqliteDeleteError(err))
                return true;
            ORM_LOG_ERROR(QString("OrmManager::deleteAllReliabilityModules: SQL failed: %1, error: %2")
                .arg(sql, err));
            rollback();
            resetSqliteSessionState(m_db, m_inTransaction);
            return false;
        }
        return true;
        };

    // 3) 按依赖顺序删除（先子表后父表）。仅保留实际使用的表：
    // - FMEA 故障树：fmea_failure_event / fmea_failure_effect / fmea_control（FMEARepositoryOrm）
    // - 图文档：GraphConnection / GraphNodePort / GraphNode / GraphDocument
    // - 模块：ReliabilityModule（ReliabilityModuleRepositoryOrm）
    const QStringList deleteSqls = {
        "DELETE FROM mission_criterion;",
        "DELETE FROM MinimalCutSetNode;",
        "DELETE FROM MinimalCutSet;",
        "DELETE FROM fmea_control;",
        "DELETE FROM fmea_failure_effect;",
        "DELETE FROM fmea_failure_event;",
        "DELETE FROM GraphConnection;",
        "DELETE FROM GraphNodePort;",
        "DELETE FROM StructureGroup;",
        "DELETE FROM GraphNode;",
        "DELETE FROM GraphDocument;",
        "DELETE FROM RBDPhaseTask;",
        "DELETE FROM ReliabilityComponent;",
        "DELETE FROM ReliabilityParams;",
        "DELETE FROM ReliabilityModule;"
    };

    for (const QString& sql : deleteSqls) {
        // 尝试执行；如果表不存在会失败，这里给出更宽松的处理：
        // 可改为：execOrRollback(QString("DELETE FROM \"%1\";").arg(tableName));
        // 并在失败时检查是否为“no such table”，则忽略该错误。
        if (!execOrRollback(sql))
            return false;
    }

    // 4) 提交事务
    if (!commit()) {
        ORM_LOG_ERROR("OrmManager::deleteAllReliabilityModules: commit failed.");
        rollback();
        resetSqliteSessionState(m_db, m_inTransaction);
        return false;
    }

    ORM_LOG_INFO("OrmManager::deleteAllReliabilityModules: all reliability modules deleted.");
    return true;
}

bool OrmManager::deleteAllGraphDocument()
{
    // 1) 验证连接句柄
    if (!isOpen()) {
        ORM_LOG_ERROR("OrmManager::deleteAllGraphDocument: database is not open.");
        return false;
    }
    QSqlDatabase db = database();
    if (!db.isValid()) {
        ORM_LOG_ERROR("OrmManager::deleteAllGraphDocument: invalid database handle.");
        return false;
    }

    // 2) 启用外键约束
    {
        QSqlQuery pragma(db);
        if (!pragma.exec("PRAGMA foreign_keys = ON;")) {
            ORM_LOG_WARN(QString("OrmManager::deleteAllGraphDocument: enable foreign_keys failed: %1")
                .arg(pragma.lastError().text()));
        }
    }

    resetSqliteSessionState(m_db, m_inTransaction);

    // 3) 开启事务
    if (!beginTransaction()) {
        ORM_LOG_ERROR("OrmManager::deleteAllGraphDocument: beginTransaction failed.");
        resetSqliteSessionState(m_db, m_inTransaction);
        return false;
    }

    auto execOrRollback = [&](const QString& sql) -> bool {
        int affected = executeNonQuery(sql);
        if (affected < 0) {
            const QString err = lastErrorText();
            if (isIgnorableSqliteDeleteError(err))
                return true;
            ORM_LOG_ERROR(QString("OrmManager::deleteAllGraphDocument: SQL failed: %1, error: %2")
                .arg(sql, err));
            rollback();
            resetSqliteSessionState(m_db, m_inTransaction);
            return false;
        }
        return true;
        };

    // 4) 依赖顺序删除（请根据真实表名调整）
    // 若已配置 ON DELETE CASCADE，可仅执行最后一条父表删除语句
    const QStringList deleteSqls = {
        // 子表
        "DELETE FROM GraphConnection;",
        "DELETE FROM GraphNodePort;",
        "DELETE FROM StructureGroup;",
        "DELETE FROM GraphNode;",
        // 父表（图文档主体)
        "DELETE FROM GraphDocument;",
    };

    for (const QString& sql : deleteSqls) {
        // 宽松处理：如果某表不存在会失败，此处直接回滚并返回 false。
        // 如需忽略“no such table”，可改为检查 lastErrorText() 并继续。
        if (!execOrRollback(sql))
            return false;
    }

    // 5) 提交事务
    if (!commit()) {
        ORM_LOG_ERROR("OrmManager::deleteAllGraphDocument: commit failed.");
        rollback();
        resetSqliteSessionState(m_db, m_inTransaction);
        return false;
    }

    ORM_LOG_INFO("OrmManager::deleteAllGraphDocument: all graph documents deleted.");
    return true;
}

bool OrmManager::setProjectInfoName(const QString& projectUuid, const QString& name)
{
    if (!isOpen()) {
        ORM_LOG_ERROR("OrmManager::setProjectInfoName: database not open");
        return false;
    }
    if (projectUuid.isEmpty()) {
        ORM_LOG_ERROR("OrmManager::setProjectInfoName: empty projectUuid");
        return false;
    }

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("UPDATE project_info SET project_name = :nm WHERE project_uuid = :pu"));
    q.bindValue(QStringLiteral(":nm"), name);
    q.bindValue(QStringLiteral(":pu"), projectUuid);
    if (!q.exec()) {
        m_lastError = q.lastError();
        ORM_LOG_ERROR(QStringLiteral("OrmManager::setProjectInfoName: UPDATE failed: %1").arg(m_lastError.text()));
        return false;
    }
    if (q.numRowsAffected() > 0)
        return true;

    QSqlQuery ins(m_db);
    ins.prepare(QStringLiteral("INSERT INTO project_info (project_uuid, project_name) VALUES (:pu, :nm)"));
    ins.bindValue(QStringLiteral(":pu"), projectUuid);
    ins.bindValue(QStringLiteral(":nm"), name);
    if (!ins.exec()) {
        m_lastError = ins.lastError();
        ORM_LOG_ERROR(QStringLiteral("OrmManager::setProjectInfoName: INSERT failed: %1").arg(m_lastError.text()));
        return false;
    }
    return true;
}

bool OrmManager::getProjectInfoName(const QString& projectUuid, QString& nameOut) const
{
    nameOut.clear();
    if (!isOpen() || projectUuid.isEmpty())
        return false;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT project_name FROM project_info WHERE project_uuid = :pu LIMIT 1"));
    q.bindValue(QStringLiteral(":pu"), projectUuid);
    if (!q.exec() || !q.next())
        return false;
    nameOut = q.value(0).toString().trimmed();
    return !nameOut.isEmpty();
}

// New helper: set/get project_info.showid_hierarchy_rule
bool OrmManager::setProjectHierarchyRule(const QString& projectUuid, int rule)
{
    if (!isOpen()) {
        ORM_LOG_ERROR("OrmManager::setProjectHierarchyRule: database not open");
        return false;
    }

    if (projectUuid.isEmpty()) {
        ORM_LOG_ERROR("OrmManager::setProjectHierarchyRule: empty projectUuid");
        return false;
    }

    // Use upsert: INSERT OR REPLACE into project_info
    QSqlQuery q(m_db);
    q.prepare("INSERT OR REPLACE INTO project_info(project_uuid, showid_hierarchy_rule) VALUES(:pu, :rule)");
    q.bindValue(":pu", projectUuid);
    q.bindValue(":rule", rule);
    if (!q.exec()) {
        m_lastError = q.lastError();
        ORM_LOG_ERROR(QString("OrmManager::setProjectHierarchyRule: SQL exec failed: %1").arg(m_lastError.text()));
        return false;
    }
    return true;
}

QPair<bool, int> OrmManager::getProjectHierarchyRule(const QString& projectUuid) const
{
    if (!isOpen()) {
        const_cast<OrmManager*>(this)->m_lastError = QSqlError(QString(),
                                                                 QStringLiteral("database is not open"),
                                                                 QSqlError::ConnectionError);
        ORM_LOG_ERROR("OrmManager::getProjectHierarchyRule: database not open");
        return { false, 0 };
    }
    if (projectUuid.isEmpty()) return { false, 0 };

    QSqlQuery q(m_db);
    q.prepare("SELECT showid_hierarchy_rule FROM project_info WHERE project_uuid = :pu LIMIT 1");
    q.bindValue(":pu", projectUuid);
    if (!q.exec()) {
        const_cast<OrmManager*>(this)->m_lastError = q.lastError();
        ORM_LOG_ERROR(QString("OrmManager::getProjectHierarchyRule: SQL exec failed: %1").arg(m_lastError.text()));
        return { false, 0 };
    }
    if (q.next()) {
        const int v = q.value(0).toInt();
        return { true, v };
    }
    return { false, 0 };
}

QString OrmManager::getFirstProjectUuid() const
{
    if (!isOpen()) return QString();
    QSqlQuery q(m_db);
    if (!q.exec(QStringLiteral("SELECT project_uuid FROM project_info LIMIT 1;")))
        return QString();
    if (q.next())
        return q.value(0).toString();
    return QString();
}