# BRT 19.20.68 预览版

## Tailscale 异地好友房

1. 房主和朋友分别安装 [Tailscale Windows 客户端](https://tailscale.com/download/windows)，用各自的账号登录并连接。
2. 如果各用自己的网络，房主在 [Tailscale 设备列表](https://login.tailscale.com/admin/machines) 找到开房电脑，点 **Share**，私下把设备共享链接发给朋友。朋友登录并接受。如果两台电脑已在同一个 tailnet 且允许互访，可以直接开房。[设备共享说明](https://tailscale.com/docs/features/sharing)
3. 房主在 BRT「联机 → 房间」点「Tailscale 开房并复制地址」。房间就绪后，把复制的游戏地址发给朋友，再进入自己的房间。
4. 朋友复制完整的游戏地址（房主的 Tailscale IPv4 和房间实际 UDP 端口），在 BRT 点「粘贴并加入」。对局期间，双方保持 BRT 和 Tailscale 运行。

## 玩法与验证范围

随包的 live68 修复了一种阵亡冷却超过 3 秒后再次按 Esc 无法换人的问题。简单人机测试已验证选角、部署和键鼠恢复。OSS 玩家实际对局及两台已登录 Tailscale 的电脑跨网进同一局待复测。Dusty 陨石缺失仍待修复。
