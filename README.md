# FMEA Workbench

独立的 FMEA 工作台。从 ReliabilityLab 抽出故障模式分析所需的领域模型、项目库和一部分界面，不依赖 QtitanRibbon、插件总线和 RBD 图。

许可证：GNU GPL-3.0。QCustomPlot 2.1.1 以 GPL-3.0 随仓库分发，见 `THIRD_PARTY.md`。

## 构建

需要 Qt 6.8（Widgets、Sql、PrintSupport）和 CMake 3.21+。

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH=D:/Qt/6.8.3/msvc2022_64
cmake --build build --config Release
```

运行前把 Qt 的 `bin` 和 `plugins/sqldrivers` 放到可执行文件旁，或执行：

```bat
D:\Qt\6.8.3\msvc2022_64\bin\windeployqt.exe build\Release\fmea-workbench.exe
```

## 已实现

- 新建 / 打开 `.proj`（SQLite）。新建时选择军用（GJB/Z 1391）或 SOD（AIAG-VDA），写入 `project_memo.fmea_severity_scale`
- 组成结构的添加、重命名、删除，以及 JSON 结构快照导入 / 导出
- 任务阶段的添加、编辑、删除，以及 JSON 任务快照导入 / 导出（不包含 RBD 拓扑）
- 故障模式清单（严酷度按所选体系夹紧），共因失效组，KPI 快照
- QCustomPlot：H 级数量趋势、最近一次快照的 S–O 散点

## 尚未迁入

原工作台里的卡片式故障模式编辑器（`CFailureEventTreeWidget`）和 Excel 三表导入仍留在 ReliabilityLab。它们和组成树、任务树绑在插件消息与 RBD 上，下一步再按菜单动作逐段接进来。
