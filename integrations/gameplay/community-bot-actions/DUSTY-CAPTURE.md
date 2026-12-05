# Dusty 占领点寻路验证

Dusty 使用旋转的复合碰撞盒判定 A 点。直接朝碰撞体原点飞时，人机会抵在仓壁外。部分碰撞盒中心与货箱和补给站重叠。验收时从可通行的占领区内部按 68 厘米网格向外搜索，使用半径 55 厘米的零售角色扫掠，找到两侧舱门的汇入路径。正式玩法在当前角色位置验证待选航段，再通过角色自身的移动输入驶入。

Steam Build 14530908 的定向回归中，测试房将 A 指定为目标。人机从出生舱出发，经内侧舱门进入 A。原版判定依次报告以下状态。

    [BRT-BOTS] objective state A owner=-1 occupying=0
    [BRT-BOTS] objective overlap A team=0
    [BRT-BOTS] objective state A owner=0 occupying=0

早先的正常 Dusty 对局也记录了 C 点从中立转为 1 队占领。其他占领区使用通用的三维绕障与真实碰撞检测。正式地图依据据点阵营、激活状态和距离选择目标。固定 A 的条件只用于上述定向回归。
