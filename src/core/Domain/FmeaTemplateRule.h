#pragma once

#include "core_global.h"
#include <string>

// FMEA 导入模板规则（与具体界面/存储解耦）
struct CORE_EXPORT FmeaTemplateRule
{
    // 规则 ID（可为 uuid，空表示尚未持久化）
    std::string id;

    // 适用的模板名称（对应 CImportFMEA 中定义/选择的模板名）
    std::string templateName;

    // 源字段名称：来自模板中“已选属性”里的列名
    std::string sourceField;

    // 该源所属分组名（用于维护每个源的分组记录，新增或修改映射时填写）
    std::string groupName;

    // 语义角色：该列在 FMEA 语义上的含义
    enum class Role
    {
        FailureModeName,   // 故障模式名称
        FailureModeCode,   // 故障模式编码
        FailureCause,      // 故障原因
        FailureEffect,     // 故障影响
        Severity,          // S
        Occurrence,        // O
        Detection,         // D
        ActionPriority,    // AP / H-M-L
        NodeIdentifier,    // 系统节点标识（用于与系统树节点绑定）
        Remark,            // 备注或附加说明
        // PFMEA 扩展角色
        ProcessCharacteristic,      // 过程特性
        ProductCharacteristic,      // 产品特性
        SpecialCharacteristicClass  // 特殊特性分类（CC/SC）
    };
    Role role{ Role::FailureModeName };

    // 语义自定义文案（UTF-8）。非空时参与导入：与 role 的领域语义配合（见导入引擎）；为空则仅按 role 领域语义处理
    std::string semanticLabel;

    // 所属层级：事件 / 原因 / 影响
    enum class Level
    {
        Event,  // FailureEvent 本身
        Cause,  // 故障原因层
        Effect  // 故障影响层
    };
    Level level{ Level::Event };

    // 是否作为“事件分组键”：为 true 时用于将多行合并为同一个 FailureEvent
    bool groupKey{ false };

    // 是否启用该规则
    bool enabled{ true };

    // 规则备注说明（纯文本）
    std::string comment;

    FmeaTemplateRule();
    ~FmeaTemplateRule();
    FmeaTemplateRule(const FmeaTemplateRule&);
    FmeaTemplateRule(FmeaTemplateRule&&);
    FmeaTemplateRule& operator=(const FmeaTemplateRule&);
    FmeaTemplateRule& operator=(FmeaTemplateRule&&);
};

#include <vector>

/** PFMEA 默认导入规则集（与 pfmeaExportMapping 对应的列映射规则） */
inline std::vector<FmeaTemplateRule> defaultPfmeaTemplateRules()
{
    auto make = [](const std::string& src, FmeaTemplateRule::Role role,
                   FmeaTemplateRule::Level lvl = FmeaTemplateRule::Level::Event,
                   bool isGroupKey = false) {
        FmeaTemplateRule r;
        r.templateName = "PFMEA";
        r.sourceField  = src;
        r.role         = role;
        r.level        = lvl;
        r.groupKey     = isGroupKey;
        return r;
    };

    return {
        make("工序编码",     FmeaTemplateRule::Role::NodeIdentifier,              FmeaTemplateRule::Level::Event, true),
        make("工序名称",     FmeaTemplateRule::Role::FailureModeName,             FmeaTemplateRule::Level::Event),
        make("故障模式编码", FmeaTemplateRule::Role::FailureModeCode,             FmeaTemplateRule::Level::Event),
        make("故障模式",     FmeaTemplateRule::Role::FailureModeName,             FmeaTemplateRule::Level::Event),
        make("故障原因",     FmeaTemplateRule::Role::FailureCause,                FmeaTemplateRule::Level::Cause),
        make("过程特性",     FmeaTemplateRule::Role::ProcessCharacteristic,       FmeaTemplateRule::Level::Event),
        make("产品特性",     FmeaTemplateRule::Role::ProductCharacteristic,       FmeaTemplateRule::Level::Event),
        make("特殊特性分类", FmeaTemplateRule::Role::SpecialCharacteristicClass,  FmeaTemplateRule::Level::Event),
        make("局部影响",     FmeaTemplateRule::Role::FailureEffect,               FmeaTemplateRule::Level::Effect),
        make("最终影响",     FmeaTemplateRule::Role::FailureEffect,               FmeaTemplateRule::Level::Effect),
        make("严酷度(S)",    FmeaTemplateRule::Role::Severity,                    FmeaTemplateRule::Level::Event),
        make("频度(O)",      FmeaTemplateRule::Role::Occurrence,                  FmeaTemplateRule::Level::Event),
        make("探测度(D)",    FmeaTemplateRule::Role::Detection,                   FmeaTemplateRule::Level::Event),
        make("AP值",         FmeaTemplateRule::Role::ActionPriority,              FmeaTemplateRule::Level::Event),
        make("备注",         FmeaTemplateRule::Role::Remark,                      FmeaTemplateRule::Level::Event),
    };
}

