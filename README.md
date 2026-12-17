# FMEA Workbench

独立的 FMEA 工作台。从 ReliabilityLab 抽出故障模式分析所需的领域模型、项目库和一部分界面，不依赖 QtitanRibbon、插件总线和 RBD 图。

许可证：GNU GPL-3.0。QCustomPlot 2.1.1 以 GPL-3.0 随仓库分发，见 `THIRD_PARTY.md`。

## 构建

需要 Qt 6.8（Widgets、Sql、PrintSupport、Xml）和 CMake 3.21+。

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
- 故障模式三列卡片：一个模式可保存多条原因和多条影响。严酷度按所选体系夹紧。右侧停靠面板可编辑检测方法、设计改进、使用补偿和备注
- 完整性检查，Excel 列关键字可保存。Excel 也可经 `tools/excel_fmea_to_snapshots.py` 导入
- 程序目录下的 `settings.xml` 记住标题、Python 路径、主窗口和新建项目对话框的位置大小、最近路径、最近项目，以及上次新建时选择的军用或 SOD 体系
- 从业务 Excel 导入组成结构、任务阶段和故障模式。列位置与 ReliabilityLab 的 `excel_fmea_to_snapshots.py` 一致：A 编码、B 产品、E 故障模式、F 原因、G 任务阶段、H/I/K 局部与高一层次和最终影响、L 严酷度、M 发生度。表头里有这些中文名时按表头对齐
- 共因失效组，KPI 快照
- QCustomPlot：H 级数量趋势、最近一次快照的 S–O 散点

## 尚未迁入

`data/failure_modes.db` 只含三个与具体产品无关的标准库：标准机械、标准电子、标准软件。构建后复制到可执行文件旁边。卡片编辑里可以用「标准库」选用故障模式，并用「标准库推荐」带出原因；这三个库没有影响条目。`examples/循环冷却泵站_FMEA.xlsx` 是可导入的示例，内容是工厂循环冷却泵站，与无人机无关。故障模式菜单可以导出 FMECA 表，并做覆盖检查。

原工作台约 1.4 万行的 `CFailureEventTreeWidget` 没有整文件搬入。当前卡片读写同一套 `fmea_failure_event` / `fmea_failure_effect` 表。建项之后不能改成自定义严酷度，也没有严酷度聚合规则的设置界面。组成树和任务树不包含 RBD、Visio。阶段 RBD 文件不入库。
