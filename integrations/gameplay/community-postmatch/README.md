# 局终同步与房间结束通知：本地候选

旧服务器将开始展示结算、开始局终和已结束都传给同一处理器。第一次信号立即置关服标志，并清除 listening。随后的 TickFlush 仍调用引擎原方法，但跳过 BRT 的 CollectTickReplicationBatch 和 CallFromTickFlushHook。12 秒后 worker 需要发房间 end；SendJsonPost 的关服检查又将这次请求在本机拦下。旧版三张地图的 6 份专服日志出现局终标志，其中 MiniFarm 的一份紧接着就是 Launcher 退出；日志没有客户端 MVP 或结算页面的回执。

候选保留引擎的正常局终事件与 BRT 状态同步。重复事件共用一个收尾任务。现有客户端连接全部离开、连续观察到空房 2 秒且从局终至少过去 12 秒，才进入关服；无可信连接样本时不会当成空房。超时兜底为该模式原生结果展示时间 + 原生局终时间 + 120 秒，触发后单独记录 postmatch_timeout。只有最终 end 通知可以在关服期间发送，HTTP 2xx 才记为已接收。不配置房间后端凭据的本地房不应发送该 HTTP 请求。

验证命令：先用 community-stack/build-payload.ps1 构建当前 main 的 PvE 补丁组合，再运行 tests/run.ps1 -BuildDirectory <构建目录>。测试实际编译构建目录中的 Backend.cpp，本机 HTTP 服务先回 204 再回 503，核对请求路径、正文及次数；同步阶段覆盖连接仍在、短暂空房、重新连接、持续空房、重复局终信号以及各模式时长。以上不证明玩家成功看过 MVP，游戏内表现另见实机验收回执。
