# 普通 PvE 的 AI 服装与涂装

19.20.45 的 MiniFarm 普通对局里，专服记下 126 次服装选择，但每条都是 `paint=None`。同一局有 88 条枪皮选择记录，两者是不同链路。玩家观察到 AI 仍穿默认服装，这与旧日志并不矛盾。

服装表声明的涂装 ID 属于特定服装，例如 `FIXER_TIGER_PTTigerYaoYi`。原版网络配装保存的是这个 ID；要验证材质定义，需先通过 `SpaceSuitPaintingRedirectionDataTable` 查出 `SkinPaintingDefinitionID`，再查通用涂装定义。旧实现直接拿服装涂装 ID 查通用表，查不到仍报告选装成功。现在没有通过两张表核验的候选不会覆盖本来的服装；有效选择保留原来的服装槽并将 `CharacterSkinConfig` 标记待复制。

检查新服装的顺序：同一局的专服先应出现 `[BRT-BOT-KIT] operator-suit=… paint=…`，且 paint 不是 None；然后在玩家视角确认场上的同一 AI 确实换装。只有前者时可以确认权威配置已写入，不能确认客户端已经渲染。任何真人的装备档案均不参与这一过程。
