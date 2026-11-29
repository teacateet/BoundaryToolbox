# 本机人机：模式、地图与验收边界

Steam Build 14530908。在本机托管大厅选择「游玩 → 人机」。19.20.56 的「随机地图 · 随机模式」覆盖全部 37 个可开房的组合，包括 14 个原生人机难度层、22 个零售模式与地图组合，以及 CircularX 的原生人机占点。每次从有效组合中等概率抽取。在地图的「随机模式」卡上，只抽该地图支持的模式。3 张原生难度卡仍按所选难度抽图。自定义卡要求本机自动房。

| 地图 | 原版排表：团队死斗人机 | 额外的原生人机层（手选） |
| --- | --- | --- |
| Warehouse | 简单 | 普通、困难 |
| DataCenter | 简单 | 普通 |
| MiniFarm | 普通 | 简单、困难 |
| CircularX | 普通、困难 | 简单 |
| OSS（猎户座空间站） | 普通、困难 | 简单 |

5 个主世界确实引用了这 14 个 Rush PvE 子关卡；每个子关卡都有 20–30 个原生队伍出生点、2 个出生区域和 74–220 个 AI 路点。DataCenter 没有困难人机子关卡，因此不显示这项。出生点和路点的存在不能代替玩家部署后的现场验收。

| 零售玩法行 | 本机人机可手选的地图 | 专服实际使用的原版规则类 |
| --- | --- | --- |
| DMTN（据点争夺） | CircularX、Oriolus、GangesRiver | PBGameMode_Capture_BP_C |
| Rush（团队死斗） | OSS、MiniFarm、CircularX、Warehouse、DataCenter | PBGameMode_Rush_BP_C |
| Purge（清除） | OSS、MiniFarm、CircularX | PBGameMode_Purge_BP_C |
| CapFlag（破坏行动） | DataCenter、RelayStation | PBGameMode_CapFlag_BP_C |
| Conquest（入侵） | GangesRiver、Oriolus | PBGameMode_Conquest_BP_C |
| WarehouseRush（仓库团队死斗） | Warehouse | PBGameMode_Rush_BP_C |
| NavalBoarding（登舰作战） | Museum | PBGameMode_NavalBoardingRush_BP_C |
| GoldenGun（金枪） | MiniFarm | BP_PBGameMode_GoldenGunRush_C |
| Hardcore（舱外活动） | Oriolus、GangesRiver、DataCenter | BP_PBGameMode_Hardcore_C |
| Dusty（尘埃） | Dusty | PBGameMode_Capture_BP_C |

这 10 行共 22 个组合，覆盖零售匹配表引用的全部 10 张地图。类名逐项来自原版 `DefaultEngine.ini` 的 `GameModeClassAliases`。仓库死斗和尘埃与其他模式共用类是原版定义。特别地，GoldenGun 原版别名选择 **GoldenGunRush** 类，不能拿同包另一个名为 GoldenGun 的类替代。所有组合都核对过主世界引用的规则子关卡，包括 DataCenter 的 `DataCenterWB_MODE_CapFlag` 和 Dusty 的 `Dusty_MODE_DMTN`。OSS 是猎户座空间站，Oriolus 是另一处坠毁地。

另有「原生人机占点 · CircularX」：`PBGameMode_Capture_PVE_BP_C` 声明启用 bots 和分数点设置事件，主世界引用 `CircularX_MODE_DMTN_PVE`。该层含 3 个可占区域、30 个出生点、4 个出生区域、20 个路点。这是独立实验卡，与表中 DMTN 的三张原规则卡不同。

`QuickPlay` 是聚合入口，没有独立规则或地图，不作为第 11 种玩法。零售地图表另有 9 个未被任何匹配模式引用的行（OSS_PSX、Wreckage、GRiver_old、farmland1、GRphase1、Farm、CircularX_Ran、SpaceHotel、DataCenterWB）；这些行不自动变为可开房主地图。候选版没有将全表强行做成地图与玩法的任意组合。

已核对手选卡、随机池、地图和规则绑定以及专服开房参数。随机抽取与备妥房间的地图或规则不一致时，拒绝进入该房间。各实验模式的占点、攻守、复活和赛后结算仍需逐场验收。

维护依据：[实验目录](../integrations/native-menu/bot-mode-catalog.json) · [大厅验证](../integrations/native-menu/verify.test.cjs) · [专服启动与环境验证](../integrations/fixed-server/local-pve-host.test.cjs) · [原版大厅已部署记录](../integrations/native-menu/evidence/20261129-next-match.json)。本次本机读包的[流式引用与出生点记录](../../pve-map-evidence-bba33e79/layers.json)、[原版别名](../../pve-map-evidence-bba33e79/aliases.log)属于维护机 QA 资料。
