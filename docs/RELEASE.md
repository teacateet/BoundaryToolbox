# BRT 19.21.0 公开测试版

源码标签与玩家 ZIP 对应。从本标签构建 Rust 启动器；Steam 联机组件使用 tools/build-steam-link.ps1 和测试 AppID 480。玩法组件由 integrations/gameplay/community-stack/build-payload.ps1 从固定上游 main 提交构建（BuildLabel public19210，启用 BirthTrace、PreorderReady、OwnerGameplay、NativeArchive、FirstLoadout、PveLayers；不含开发探针）。官方预编译组件必须匹配工具箱内的 SHA-256。使用 tools/package-preview.ps1 -PublicSpacewarPreview 打包，tools/test-player-install.ps1 在隔离副本回归。
发布构建还需要将 Cargo registry、编译目标目录和源码目录通过 rustc 的 --remap-path-prefix 映射为通用路径，并设置 MSVC /PDBALTPATH:%_PDB%，避免编译产物含维护者目录。
