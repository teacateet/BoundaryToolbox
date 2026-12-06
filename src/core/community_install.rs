//! 离线校验随包的社区基础组件，只向玩家所选的 Steam 安装补齐文件。
use super::{
    InstallCancelToken, InstallProgress, InstallerCore, ProgressReporter,
    pathing::validate_win64_path,
};
use anyhow::{Context, Result, ensure};
use sha2::{Digest, Sha256};
use std::{
    fs::{self, File},
    io::{self, Read, Seek},
    path::{Component, Path, PathBuf},
};
use uuid::Uuid;
use zip::ZipArchive;
#[path = "live47_install.rs"]
mod live47;
#[path = "obsolete_components.rs"]
mod obsolete;

pub const REPOSITORY: &str = "https://github.com/STanJK/ProjectRebound";
const META: &str = "BoundaryMetaServer-main/";
const VERSION_MARKER: &str = "project_rebound_version.txt";
const REQUIRED: &[&str] = &[
    "dxgi.dll",
    "DT_ItemType.json",
    "steam_appid.txt",
    "Payload.dll",
    "nodejs/node.exe",
    "ServerLauncher/ProjectReboundServerLauncher.exe",
    "ServerLauncher/slint_cpp.dll",
    "ServerLauncher/serverconfig.json",
    "BoundaryMetaServer-main/index.js",
    "BoundaryMetaServer-main/game/loadoutStore.js",
    "BoundaryMetaServer-main/game/definitions/DT_WeaponDefinition.json",
    "BoundaryMetaServer-main/node_modules/body-parser/package.json",
    "BoundaryMetaServer-main/node_modules/express/package.json",
    "BoundaryMetaServer-main/node_modules/protobufjs/package.json",
];

const OFFLINE_PINS: &str = include_str!("../../tools/offline-components.sha256");

#[derive(Debug)]
pub(crate) struct PayloadSwitchRequired {
    pub(crate) sha256: String,
}

impl std::fmt::Display for PayloadSwitchRequired {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        write!(f, "发现未知的 Payload.dll，已保留原文件。请在 BRT 中确认「备份并切换」。SHA-256: {}", self.sha256)
    }
}

impl std::error::Error for PayloadSwitchRequired {}

fn check(cancel: &InstallCancelToken) -> Result<()> {
    ensure!(!cancel.is_cancelled(), "安装已取消");
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::{process::Command, sync::{Arc, Mutex}};

    fn capturing_core(home: &Path) -> (InstallerCore, Arc<Mutex<Vec<String>>>) {
        let log = Arc::new(Mutex::new(Vec::new()));
        let output = log.clone();
        (InstallerCore {
            runtime_dir: home.into(),
            installer_home: home.into(),
            logger: Arc::new(move |line| output.lock().unwrap().push(line)),
            github_proxy_prefix: Default::default(),
            network_proxy_url: Default::default(),
        }, log)
    }

    #[test]
    fn failure_and_cancellation_are_distinct_in_the_install_log() -> Result<()> {
        let home = std::env::temp_dir().join(format!("brt-install-trace-{}", Uuid::new_v4()));
        let target = home.join("Win64");
        let (core, log) = capturing_core(&home);
        let progress: ProgressReporter = Arc::new(|_| {});
        let error = core.install_community(&target, progress.clone(), InstallCancelToken::new(), None).unwrap_err();
        assert!(log.lock().unwrap().last().unwrap().contains(&format!("[INSTALL] 安装失败：{error:#}")));
        fs::create_dir_all(&target)?;
        let exe = target.join(crate::core::GAME_EXE);
        fs::write(&exe, b"not executed")?;
        let cancel = InstallCancelToken::new();
        cancel.cancel();
        let error = core.install_community(&target, progress, cancel, None).unwrap_err();
        assert!(log.lock().unwrap().last().unwrap().contains(&format!("[INSTALL] 已收到取消请求，安装未完成：{error:#}")));
        fs::remove_file(exe)?;
        fs::remove_dir(target)?;
        fs::remove_dir(home)?;
        Ok(())
    }

    #[test]
    #[ignore = "requires a retail executable and the extracted offline BRT player package"]
    fn verified_packages_then_staging_failure_log_exact_path_without_writing_game() -> Result<()> {
        let source = PathBuf::from(std::env::var_os("BOUNDARY_QA_WIN64").context("Missing BOUNDARY_QA_WIN64")?);
        let bundle = PathBuf::from(std::env::var_os("BOUNDARY_QA_BUNDLE_DIR").context("Missing BOUNDARY_QA_BUNDLE_DIR")?);
        let home = std::env::temp_dir().join(format!("brt-stage-trace-{}", Uuid::new_v4()));
        let target = home.join("Win64");
        fs::create_dir_all(&target)?;
        let exe = target.join(crate::core::GAME_EXE);
        fs::copy(source.join(crate::core::GAME_EXE), &exe)?;
        let scratch = home.join("install");
        fs::write(&scratch, b"qa regular file")?;
        let (mut core, log) = capturing_core(&home);
        core.runtime_dir = bundle;
        let error = core.install_community(&target, Arc::new(|_| {}), InstallCancelToken::new(), None).unwrap_err();
        assert!(error.downcast_ref::<io::Error>().is_some());
        assert!(error.to_string().contains(&format!("无法创建工具箱暂存目录：{}", scratch.display())));
        let lines = log.lock().unwrap();
        let marks = ["离线包校验通过：base.zip", "离线包校验通过：server.zip", "离线包校验通过：node.zip", "准备工具箱暂存目录", "[INSTALL] 安装失败："];
        let mut seen = lines.iter();
        for mark in marks {
            assert!(seen.any(|line| line.contains(mark)), "missing phase: {mark}");
        }
        assert!(lines.last().unwrap().contains(&format!("{error:#}")));
        assert!(lines.iter().all(|line| !line.contains("安装完成")));
        println!("{}", lines.join("\n"));
        assert_eq!(fs::read_dir(&target)?.count(), 1);
        assert_eq!(hash(&exe)?, hash(&source.join(crate::core::GAME_EXE))?);
        assert_eq!(fs::read(&scratch)?, b"qa regular file");
        fs::remove_file(scratch)?;
        fs::remove_file(exe)?;
        fs::remove_dir(target)?;
        fs::remove_dir(home)?;
        Ok(())
    }

    #[test]
    fn missing_or_corrupt_offline_component_fails_without_fetching() -> Result<()> {
        let root = std::env::temp_dir().join(format!("brt-dep-{}", Uuid::new_v4()));
        fs::create_dir(&root)?;
        let part = root.join("server.zip");
        let expected = format!("{:x}", Sha256::digest(b"fixture package"));
        let cancel = InstallCancelToken::new();
        assert!(verified_archive(&part, &expected, &cancel).unwrap_err().to_string().contains("缺少离线组件"));
        fs::write(&part, b"fixture package")?;
        let mut verified = verified_archive(&part, &expected, &cancel)?;
        let mut data = Vec::new();
        verified.read_to_end(&mut data)?;
        assert_eq!(data, b"fixture package");
        drop(verified);
        fs::write(&part, b"corrupt")?;
        assert!(verified_archive(&part, &expected, &cancel).unwrap_err().to_string().contains("校验失败"));
        fs::remove_file(&part)?;
        fs::remove_dir(root)?;
        Ok(())
    }

    #[test]
    fn excludes_player_data_and_legacy_tools() {
        for path in [
            "BoundaryMetaServer-main/data/loadouts/example.json",
            "BoundaryMetaServer-main/proxy.js",
            "startgame.bat",
            "ProjectBoundarySteam-Win64-Shipping.exe",
        ] {
            assert!(selected(1, path).is_none());
        }
        assert_eq!(selected(0, "Release/dxgi.dll"), Some("dxgi.dll"));
        assert!(selected(0, "Release/Payload.dll").is_none());
        assert!(selected(2, "node-v24.22.3-win-x64/npm.cmd").is_none());
    }
    #[test]
    fn conflict_and_rollback_keep_user_files() -> Result<()> {
        let root = std::env::temp_dir().join(format!("brt-install-{}", Uuid::new_v4()));
        let (src, dst) = (root.join("stage"), root.join("target"));
        fs::create_dir_all(&src)?;
        fs::create_dir_all(dst.join("ServerLauncher"))?;
        fs::write(src.join("Payload.dll"), b"new")?;
        fs::write(dst.join("Payload.dll"), b"custom")?;
        fs::write(
            dst.join("ServerLauncher/serverconfig.json"),
            b"custom settings",
        )?;
        assert!(pending(&dst, &src, &["Payload.dll".into()]).is_err());
        assert!(pending(&dst, &src, &["ServerLauncher/serverconfig.json".into()])?.is_empty());
        fs::create_dir(src.join("dir"))?;
        fs::write(src.join("dir/first"), b"write")?;
        assert!(
            publish(
                &src,
                &dst,
                &["dir/first".into(), "Payload.dll".into()],
                &InstallCancelToken::new(),
                || Ok(())
            )
            .is_err()
        );
        assert!(!dst.join("dir").exists());
        assert_eq!(fs::read(dst.join("Payload.dll"))?, b"custom");
        assert_eq!(
            fs::read(dst.join("ServerLauncher/serverconfig.json"))?,
            b"custom settings"
        );
        fs::remove_dir_all(root)?;
        Ok(())
    }
    #[test]
    #[ignore = "requires a retail executable and the extracted offline BRT player package"]
    fn upstream_install_into_clean_game_directory() -> Result<()> {
        let game = PathBuf::from(
            std::env::var_os("BOUNDARY_QA_WIN64").context("Missing BOUNDARY_QA_WIN64")?,
        )
        .join(crate::core::GAME_EXE);
        let qa = Path::new(env!("CARGO_MANIFEST_DIR")).join(".workflow/qa");
        let root = qa.join(format!("community-{}", Uuid::new_v4()));
        let dst = root.join("ProjectBoundary/Binaries/Win64");
        fs::create_dir_all(&dst)?;
        fs::copy(&game, dst.join(crate::core::GAME_EXE))?;
        let mut core = InstallerCore::new(Arc::new(|_| {}))?;
        core.runtime_dir = PathBuf::from(
            std::env::var_os("BOUNDARY_QA_BUNDLE_DIR").context("Missing extracted BRT directory: BOUNDARY_QA_BUNDLE_DIR")?,
        );
        core.installer_home = qa.join("community-install-cache");
        let progress: ProgressReporter = Arc::new(|_| {});
        let first = core.install_community(&dst, progress.clone(), InstallCancelToken::new(), None)?;
        assert!(first.contains("已补齐"));
        assert_eq!(hash(&dst.join("Payload.dll"))?, live47::SHA);
        let files = crate::core::process::launch_files(&dst);
        let config: serde_json::Value = serde_json::from_slice(&fs::read(dst.join("ServerLauncher/serverconfig.json"))?)?;
        assert_eq!(config["difficulty"], "normal");
        assert_eq!(config["map"], "CircularX");
        assert!(!files.server_dir.join("data/loadouts").exists());
        let node=Command::new(&files.node_exe).current_dir(&files.server_dir).args(["-e","for(const p of ['express','body-parser','protobufjs'])require(p);console.log(process.version)"]).output()?;
        ensure!(
            node.status.success(),
            "{}",
            String::from_utf8_lossy(&node.stderr)
        );
        let plan = crate::core::local_profile::prepare(&core.installer_home, &files)?;
        ensure!(
            matches!(plan, crate::core::local_profile::ProfilePlan::Managed(_)),
            "新安装档案未被 BRT 识别"
        );
        assert_eq!(hash(&game)?, hash(&dst.join(crate::core::GAME_EXE))?);
        let again = core.install_community(&dst, progress, InstallCancelToken::new(), None)?;
        assert!(again.contains("保持不变"));
        println!(
            "{first} Node {}；二次安装未覆盖。证据目录 {}",
            String::from_utf8_lossy(&node.stdout).trim(),
            dst.display()
        );
        Ok(())
    }
}
fn hash(path: &Path) -> Result<String> {
    let mut sha = Sha256::new();
    let mut file = File::open(path).with_context(|| format!("无法打开待校验文件：{}", path.display()))?;
    io::copy(&mut file, &mut sha).with_context(|| format!("无法读取待校验文件：{}", path.display()))?;
    Ok(format!("{:x}", sha.finalize()))
}
fn present(root: &Path) -> bool {
    REQUIRED
        .iter()
        .all(|p| fs::metadata(root.join(p)).is_ok_and(|m| m.is_file() && m.len() > 0))
}
fn selected(group: usize, name: &str) -> Option<&str> {
    match group {
        0 => name
            .strip_prefix("Release/")
            .filter(|s| matches!(*s, "dxgi.dll" | "DT_ItemType.json" | "steam_appid.txt")),
        1 if matches!(
            name,
            "Payload.dll"
                | VERSION_MARKER
                | "ServerLauncher/ProjectReboundServerLauncher.exe"
                | "ServerLauncher/slint_cpp.dll"
                | "ServerLauncher/serverconfig.json"
        ) =>
        {
            Some(name)
        }
        1 => name
            .strip_prefix(META)
            .filter(|p| {
                matches!(
                    *p,
                    "index.js" | "package.json" | "package-lock.json" | "LICENSE.txt"
                ) || p.starts_with("game/")
                    || p.starts_with("node_modules/")
            })
            .map(|_| name),
        2 => match name.strip_prefix("node-v24.22.3-win-x64/")? {
            "node.exe" => Some("nodejs/node.exe"),
            "LICENSE" => Some("nodejs/LICENSE"),
            _ => None,
        },
        _ => None,
    }
}

fn verified_archive(path: &Path, expected: &str, cancel: &InstallCancelToken) -> Result<File> {
    let name = path.file_name().unwrap_or_default().to_string_lossy();
    let mut file = File::open(path).with_context(|| format!(
        "缺少离线组件 {name} 或无法读取。请将完整玩家 ZIP 重新解压到新文件夹，再运行其中的 BRT.exe。"
    ))?;
    let mut sha = Sha256::new();
    let mut buffer = [0u8; 64 * 1024];
    loop {
        check(cancel)?;
        let read = file.read(&mut buffer).with_context(|| format!("无法读取离线组件：{}", path.display()))?;
        if read == 0 { break; }
        sha.update(&buffer[..read]);
    }
    ensure!(format!("{:x}", sha.finalize()) == expected,
        "离线组件 {name} 校验失败。请重新解压完整玩家 ZIP，再点「安装社区环境」。");
    file.rewind().with_context(|| format!("无法重新定位离线组件：{}", path.display()))?;
    Ok(file)
}

fn extract(
    archives: Vec<(&str, File)>,
    stage: &Path,
    cancel: &InstallCancelToken,
) -> Result<Vec<PathBuf>> {
    let mut files = Vec::new();
    for (group, (archive_name, file)) in archives.into_iter().enumerate() {
        let mut z = ZipArchive::new(file).with_context(|| format!("无法打开 ZIP：{archive_name}"))?;
        for i in 0..z.len() {
            check(cancel)?;
            let mut entry = z.by_index(i).with_context(|| format!("无法读取 {archive_name} 条目 #{i}"))?;
            if entry.is_dir() {
                continue;
            }
            let Some(name) = selected(group, entry.name()) else {
                continue;
            };
            ensure!(
                !entry.is_symlink()
                    && !name.contains(['\\', ':'])
                    && Path::new(name)
                        .components()
                        .all(|c| matches!(c, Component::Normal(_))),
                "归档中存在无效路径"
            );
            let rel = PathBuf::from(name);
            let dest = stage.join(&rel);
            let parent = dest.parent().unwrap();
            fs::create_dir_all(parent).with_context(|| format!("无法创建解压目录：{}", parent.display()))?;
            let mut out = File::create_new(&dest).with_context(|| format!("无法创建暂存文件：{}", dest.display()))?;
            io::copy(&mut entry, &mut out).with_context(|| format!("无法将 {archive_name} 解压到 {}", dest.display()))?;
            files.push(rel);
        }
    }
    ensure!(present(stage), "发布包缺少必要的运行文件");
    // 上游的 Warehouse 不是原作普通人机队列地图。只改暂存的新配置，保留玩家已有选择。
    let config = stage.join("ServerLauncher/serverconfig.json");
    let mut settings: serde_json::Value = serde_json::from_slice(&fs::read(&config)?)?;
    ensure!(settings["offline"] == true && settings["difficulty"] == "normal" && settings["mode"] == "pve", "发布包内房间配置与预期不符");
    settings["map"] = "CircularX".into();
    settings["serverName"] = "BRT".into();
    fs::write(config, serde_json::to_vec_pretty(&settings)?)?;
    Ok(files)
}

fn linked(meta: &fs::Metadata) -> bool {
    #[cfg(windows)]
    {
        use std::os::windows::fs::MetadataExt;
        meta.file_attributes() & 0x400 != 0
    }
    #[cfg(not(windows))]
    {
        meta.file_type().is_symlink()
    }
}
fn pending(target: &Path, stage: &Path, files: &[PathBuf]) -> Result<Vec<PathBuf>> {
    let mut add = Vec::new();
    for rel in files {
        let mut path = target.to_path_buf();
        for part in rel.components() {
            path.push(part);
            match fs::symlink_metadata(&path) {
                Ok(meta) => ensure!(!linked(&meta), "组件路径含重定向：{}", path.display()),
                Err(e) if e.kind() == io::ErrorKind::NotFound => break,
                Err(e) => return Err(e).with_context(|| format!("无法检查现有组件路径：{}", path.display())),
            }
        }
        let dest = target.join(rel);
        if dest.try_exists().with_context(|| format!("无法检查现有组件：{}", dest.display()))? {
            ensure!(dest.is_file(), "路径不是文件：{}", dest.display());
            if rel == Path::new("ServerLauncher/serverconfig.json") {
                continue;
            }
            // 上游标记仅供显示版本；它不证明该目录里的二进制兼容性。
            // 保留玩家原件，也不让它阻止补齐缺失运行文件。
            if rel == Path::new(VERSION_MARKER) {
                continue;
            }
            if rel == Path::new("steam_appid.txt")
                && fs::read_to_string(&dest)?.trim() == fs::read_to_string(stage.join(rel))?.trim()
            {
                continue;
            }
            ensure!(
                hash(&dest)? == hash(&stage.join(rel))?,
                "现有组件与随包版本不同，已保留原件：{}。请把本次安装日志发给维护者；Steam 验证不会替换社区组件。",
                rel.display()
            );
        } else {
            add.push(rel.clone());
        }
    }
    Ok(add)
}
fn ensure_parents(path: &Path, created: &mut Vec<PathBuf>) -> Result<()> {
    if path.is_dir() {
        ensure!(!linked(&fs::symlink_metadata(path)?), "组件目录含重定向");
        return Ok(());
    }
    ensure_parents(path.parent().context("无效目录")?, created)?;
    fs::create_dir(path).with_context(|| format!("无法创建游戏组件目录：{}", path.display()))?;
    created.push(path.to_path_buf());
    Ok(())
}
fn publish<T>(
    stage: &Path,
    target: &Path,
    files: &[PathBuf],
    cancel: &InstallCancelToken,
    finish: impl FnOnce() -> Result<T>,
) -> Result<T> {
    let (mut made, mut dirs) = (Vec::new(), Vec::new());
    let result = (|| {
        for rel in files {
            check(cancel)?;
            let dest = target.join(rel);
            ensure_parents(dest.parent().unwrap(), &mut dirs)?;
            let src = stage.join(rel);
            let mut source = File::open(&src).with_context(|| format!("无法读取暂存组件：{}", src.display()))?;
            let mut out = File::create_new(&dest).with_context(|| format!("无法创建游戏组件：{}", dest.display()))?;
            made.push(dest);
            io::copy(&mut source, &mut out).with_context(|| format!("无法写入游戏组件：{}", target.join(rel).display()))?;
        }
        check(cancel)?;
        finish()
    })();
    if result.is_err() {
        for path in made.iter().rev() {
            let _ = fs::remove_file(path);
        }
        for dir in dirs.iter().rev() {
            let _ = fs::remove_dir(dir);
        }
    }
    result
}

impl InstallerCore {
    pub fn install_community(
        &self,
        target: &Path,
        progress: ProgressReporter,
        cancel: InstallCancelToken,
        confirmed_payload_sha256: Option<&str>,
    ) -> Result<String> {
        let result = self.install_community_inner(target, progress, &cancel, confirmed_payload_sha256);
        match &result {
            Ok(_) => self.log("[INSTALL] 安装完成。"),
            // 已经记录等待确认；这不是安装失败，UI 仍需收到原错误类型。
            Err(error) if error.is::<PayloadSwitchRequired>() => {}
            Err(error) if cancel.is_cancelled() => self.log(format!("[INSTALL] 已收到取消请求，安装未完成：{error:#}")),
            Err(error) => self.log(format!("[INSTALL] 安装失败：{error:#}")),
        }
        result
    }

    fn install_community_inner(
        &self,
        target: &Path,
        progress: ProgressReporter,
        cancel: &InstallCancelToken,
        confirmed_payload_sha256: Option<&str>,
    ) -> Result<String> {
        self.log(format!("[INSTALL] 检查游戏安装：{}", target.display()));
        validate_win64_path(target)?;
        ensure!(
            target.join(super::GAME_EXE).is_file() && !linked(&fs::symlink_metadata(target)?),
            "请选择游戏本体所在的 Win64 目录"
        );
        check(cancel)?;
        let bundled = live47::validated_bundle(&self.runtime_dir, target)?;
        let payload = live47::inspect(target)?;
        if let Some(expected) = confirmed_payload_sha256 {
            ensure!(payload.as_deref() == Some(expected),
                "待切换的 Payload.dll 已发生变化，已保留原文件。请重新点「安装社区环境」。");
        }
        let switching = payload.as_deref().is_some_and(|sha| !live47::is_known(sha));
        if switching {
            let sha256 = payload.as_deref().unwrap();
            if confirmed_payload_sha256.is_none() {
                self.log(format!("[INSTALL] 未识别 Payload.dll，等待玩家确认。SHA-256: {sha256}"));
                return Err(PayloadSwitchRequired { sha256: sha256.to_owned() }.into());
            }
            live47::ensure_stopped()?;
            self.log(format!("[INSTALL] 玩家已确认切换，开始校验其他组件。原 Payload.dll SHA-256: {sha256}"));
        }
        // 第三方组件切换即使目录齐全，也必须走完整的离线校验。
        if !switching && present(target) {
            self.log("[INSTALL] 所需基础组件已存在，检查玩法组件版本。");
            let backup = live47::finish(target, &bundled, payload.as_deref())?;
            let message = if backup.is_some() {
                "已更新本地人机玩法至 live69，已备份旧组件并保留玩家配装。".into()
            } else { "已安装 live69；当前组件和玩家配装保持不变。".into() };
            return Ok(obsolete::finish(message, target, &self.runtime_dir, &bundled));
        }
        let notify = |value, title: &str, detail: &str| {
            progress(InstallProgress {
                value,
                title: title.to_owned(),
                detail: detail.to_owned(),
            })
        };
        let source = self.runtime_dir.join("components/offline");
        let mut archives = Vec::new();
        for (index, pin) in OFFLINE_PINS.lines().enumerate() {
            let (digest, name) = pin.split_once("  ").context("无效的内置组件清单")?;
            notify(index as f32 / 4.0, "校验随包离线组件", name);
            archives.push((name, verified_archive(&source.join(name), digest, cancel)?));
            self.log(format!("[INSTALL] 离线包校验通过：{name}"));
        }
        let scratch = self.installer_home.join("install");
        self.log(format!("[INSTALL] 准备工具箱暂存目录：{}", scratch.display()));
        fs::create_dir_all(&scratch).with_context(|| format!("无法创建工具箱暂存目录：{}", scratch.display()))?;
        let stage = scratch.join(format!("stage-{}", Uuid::new_v4()));

        fs::create_dir(&stage).with_context(|| format!("无法创建本次安装的暂存目录：{}", stage.display()))?;
        let result = (|| -> Result<String> {
            notify(0.77, "校验安装文件", "正在检查现有组件与档案。");
            self.log("[INSTALL] 正在解压离线组件到暂存目录。");
            let mut files = extract(archives, &stage, cancel)?;
            if payload.is_some() {
                files.retain(|p| p != Path::new("Payload.dll"));
            } else {
                fs::copy(&bundled, stage.join("Payload.dll")).with_context(|| format!("无法将玩法组件复制到暂存目录：{}", stage.display()))?;
                ensure!(hash(&stage.join("Payload.dll"))? == live47::SHA, "玩法组件校验失败");
            }
            self.log(format!("[INSTALL] 正在检查游戏目录中的现有组件与冲突：{}", target.display()));
            let add = pending(target, &stage, &files)?;
            if files.iter().any(|p| p == Path::new(VERSION_MARKER))
                && !add.iter().any(|p| p == Path::new(VERSION_MARKER)) {
                self.log("[INSTALL] 保留已有 ProjectRebound 版本标记；按实际运行文件检查兼容性。");
            }
            check(cancel)?;
            notify(0.90, "安装社区组件", "仅补齐缺失文件，保留现有房间配置。");
            self.log(format!("[INSTALL] 准备向游戏目录补齐 {} 个文件。", add.len()));
            let backup = publish(&stage, target, &add, cancel, || {
                self.log("[INSTALL] 正在回读安装结果和检查玩法组件。");
                ensure!(present(target), "安装目录的文件在操作期间发生变化，请重新检查");
                live47::finish(target, &bundled, payload.as_deref())
            })?;
            self.log(format!("[INSTALL] 已补齐 {} 个社区组件文件。", add.len()));
            notify(1.0, "安装完成", "ProjectRebound V0.8.4 · BRT live69");
            let mut message = format!(
                "社区环境安装完成：已补齐 {} 个文件，live69 已就绪。现在可以进入原版大厅。",
                add.len()
            );
            if let Some(backup) = backup.filter(|_| switching) {
                let relative = backup.strip_prefix(target).unwrap_or(&backup);
                self.log(format!("[INSTALL] 旧 Payload.dll 已备份并校验：{}", backup.display()));
                message.push_str(&format!("\n旧 Payload.dll 备份（Win64 内）：{}", relative.display()));
            }
            Ok(obsolete::finish(message, target, &self.runtime_dir, &bundled))
        })();
        if let Err(error) = fs::remove_dir_all(&stage) {
            self.log(format!("[INSTALL] 未能清理暂存目录 {}：{error}", stage.display()));
        }
        result
    }
}
