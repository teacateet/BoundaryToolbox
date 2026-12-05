use super::{hash, linked};
use anyhow::{Context, Result, ensure};
use std::{fs, io, os::windows::ffi::OsStrExt, path::{Path, PathBuf}};
use uuid::Uuid;
use windows::{Win32::Storage::FileSystem::{ReplaceFileW, REPLACE_FILE_FLAGS}, core::PCWSTR};

pub(super) const SHA: &str = "eac6f1faf51d2dc53b0a1810b5ba10cbc179d608155cc9c14f2910342ec47c2b";
const RETAIL: &str = "181c49ffb522b3eb01014c84fd9d3a2a5c0b66ae80a6a6addff4bdd6f8125843";
const UPGRADABLE: &[&str] = &[
    "89a542afa5a37399a44da96fe3a8b3313aec6e1c8bd2bffcf1f98b124c9cc7c3", // 19.20.64-66
    "9965ed2cf183d7a5c18928d92d20c76ed75cacacae352f3ca76160475b292b29", // 19.20.67-68
    "b03484a5ed1aeea9dea2e2899ebb84e2550f33da955766d944b6a4ba8219dd29", // 19.20.63
    "1b2ec727fe989e8410678ef09f0585504a5964ef0bac30799b2540d3d9976e89", // 19.20.62
    "80ce884079af7bf6f1b07d817c2b305ed0cc399ecd4a017de6a6568559960994", // 19.20.61
    "3aaabf448c401416333e9f670cfea6687ee2ec33dc09325cc8e0129f80a2879e", // 19.20.60
    "95a900ad2363e1e2818d9b712b8ba90fb9341e70aa517cee1aa7e42933806201", // 19.20.60 QA component
    "55b331ad9ef6bbea882cb99ac72eb6c1a35b497e000f950c5201d69f99267cfd", // 19.20.59
    "44ccbf9c5f0c5ad1955d8f4706c022cca03b896032e2a1e8224912e88b2e4cfb", // 19.20.59 QA component
    "e326fb4b7914d18930c1e49235106189b40fedb2e46f112680bc45ac05df18f8", // 19.20.58
    "90c18147fe7cd7d12b7d57d85f8543b4e13c953aff45e6ffa5b6168fe4bd0f03", // 19.20.58 QA component
    "d0c3bc37db7e7ff45244e5357a2e2108d353eee991603e45c0a6aa7f9ef3ca5f", // 19.20.57
    "f7d92c35623d6b587949f3fd1346ef720f04ef654bcc5c1ac334ffca2adc7cd6", // 19.20.57 QA component
    "943bee937c6407a889c4c29c473ff8ad4a457262fafce79077013a8a42146b84", // 19.20.56
    "a11e3096cd82e5ed576f574a450efcf58261e0dedcf60edc147d4d175955ef6e", // 19.20.56 QA component
    "b890139bb0100dc74899613bdfc94c8e82c91e0f588bee3287b9e114095aa079", // 19.20.55
    "7877a43bf77034dc21cc82c991d7297b7d5a81e499b01d7abb2e22917eda4a66", // 19.20.55 QA component
    "3e1c873d07110b464cd7fc6a720e449f93d7b57e1e8915970d4d6072babe6198", // 19.20.54
    "ca175b0062cd8fd3c038a20420144d3ae744ebc7694341fda91757be3db16630", // 19.20.54 QA component
    "e64f587a19d20935de87619cea96fee3266b1cce5f398b48eda32890ae6ab03c", // 19.20.53
    "8f24780a572119d26f4f1ae20f626e9d38bfffff16738142ad5fac9262efabf6", // 19.20.53 QA component
    "b1c2e4442adcb3c96f6ac321a722b33cf07fff8b890ee88760083c843ece2fe6", // 19.20.52
    "e376b8d18212acb36e856dba4c5912eb9b4996cba59d6980ea448e0b8b8afe50", // 19.20.52 QA component
    "dacc2b0b8927096f3110370c185bffcd6236d81672459d6682414e0727f51669", // 19.20.51
    "05ad075cffde9c703d612c8d0d044d16df6644821c0e2ff53769d5e60c457f7f", // 19.20.51 QA component
    "bdb3cfcd7e9fb7c82ef89ca3ebbe6993cc5f3a763db9032587570656833dc29b", // 19.20.50
    "9f49f0d5d41dbebf60ab7cffcc1abeb420b2fcd590c88d8b46e03ae1dcc57957", // 19.20.50 QA component
    "2cb2456cfba8a936212ac89e52e4c5c426bba295128e85f187a4b98e0b03b047", // 19.20.49
    "34ad2c934de604acb265a1ec2b513071dada7ba91d5859196dc1d4ce4dce97a5", // 19.20.48
    "7d1edf74c0868efa42a32505220c2169fd2081b17abaa9152acd4348adc19fe6", // 19.20.47
    "93f7caf065c04f98b2646e0633e16ff3243938eb692b4b52cd6cbbdc0723512c", // 19.20.46 玩家包
    "97eb975377657151406c74ff9a7110ac613ad60402dac6ce76229e734bea7f4e", // 19.20.45 玩家包
    "e4f480c54a6f792e1b40eb7e61b642c89e7e755d6b78c448b9a2ec042465c63c", // 19.20.43 / 19.20.44 正式玩法组件
    "4f70488812902f278091ee29ba7c1032cf1263dae1d4535eba2ddca69d762213", // 19.20.43 枪配读回候选
    "9f540df868777293ed740466c5a4d661e997ffe9fc166a3ce0c0d011d3919708", // 当前原始组件
    "64c18bfbc8f4b4649913d5798923bc064d1cf8dd2070dc3b4683ae40b377e4e6", // 19.20.43 待机挂点候选
    "9f3072a90f144b6cb5de2b87247be748882045947a2738b9ac42405779b9e18f", // 枪配读回候选原始组件
    "f5fb23005bdcb8a030fb01908e79e28d3cc76b83da55a4767467b8c9354d8720", // 19.20.43 首轮 AI 配装候选
    "f1f39d50c89f8704d188a357c585b812f0410e5ecdafe6493481afc95d0e1743", // 待机挂点候选原始组件
    "97fee916b272158a83f7888b0bbd77550c337730d3be378f30d6e82b1d76c7d6", // 19.20.43 复活换装联测包
    "820f05ebb3586a3dd76e331adbd7b26cb119129e1f98e0b4c3b48d75ea881526", // 首轮 AI 配装候选原始组件
    "882b0d50e80de5adcd6009153c7924d044bae9359aa0129b1d9cc5cf7ffd7967", // 19.20.43 首个本地候选包
    "f5ff5322b2ab8e1a3c8ad7c01dd4280d4c9e6fc56e26ac606131a24ad11f0fe2", // 上一个联测包的原始组件
    "99358bf3bf67d46095406ab72e0007b27d55529e6962f9b8eca37aa77d02222f", // 19.20.42 玩家包
    "f8758ce2bd068b1b4c239103e2617f3b2de4a26ea53a5cb31e4ccb7f9dca81cd", // live47 原始组件
    "aac377cf254d20793b165ba66213cc06caaf0dae300e22688b0c265fce9a3506", // 19.20.41 玩家包
    "df065ee7b9092c2a5bc2bfb886fd38ec9f36a0792592f5ae14c9e4ecf7c26b7d", // live46 原始玩家组件
    "38b24830120df106b636e7ce02163efdc1bd60ae9ab6134936ce515409685ac3", // live45 原始玩家组件
    "40780fd95da980868e15ba8f6af898206ea67f6d66561c3f29a7097ef7673104", // 19.20.40 玩家包
    "232147d406128a23c6fd4b7fc5092dbb69d0494a5d303834d185fc6ae9823fb1", // live44-radar 原始玩家构建，安装时统一为随包文件
    "dbacaf4a67fd953c90864df4b0205edb4c58b52784a9b028bc930a54017f6711", // 19.20.39 玩家包
    "4e295446c880834e62b295db98775cd03bb7be067cc17ae5b475812ee06dffd0", // live43 原始发布构建
    "d679ad4f972b8a974a3dafb2e23d72076b14bbfa25448e203f1f0e92a3899c05", // 19.20.38 玩家包
    "b4358e1e02d43e1e5c92643924f712f42eb30fdc3ced02d9d77eedc8e800fdac", // live42 原始发布构建
    "b6195bf1a68e6ffe005888baf22dd12f91c4c8938e69de48702160dcad4b2bc0", // 19.20.37 玩家包
    "3a354fb37987eac6b90020d19869fe075ec507d5c725612202f9d3989dc8a3e5", // live41 原始发布构建
    "0c18c5bfc9d923be2bf6162e68ddc70f014eb0a79e4eec7a37f91bef9b860941", // 19.20.36 玩家包
    "8cd64aa31e0ab2b200dd04893567a8a4641d98b8742bf0f454f549a310c056c0", // live40 原始发布构建
    "6982f63b4542429157b3a48f99bf2daa38cf7616d3dc47e1381817f221c1a30e", // 19.20.35 玩家包
    "cf5ae98d7a5ba835b3f7f98eaeddad778079be98e3a46c3c546fdf6a4ecc9bb9", // live39 原始发布构建
    "acaaaf17837ac418cf1350c586ca7c06c8d62f04348e0a9dc3e4d6c77d43e455", // 上游 V0.8.4
    "7bbb6bb2a8225fc71d8a8ac5deac0a4e1356e422afb7fcc7d0acc0f7957fc24c", // 上游 Stable
    "c1771cf3fdb95cd409778e8f4c46bea025032be4347f1dca071ac5476a94a61c",
    "fe0f849590ba95ac5263f146ec416152a4c669a980e2b6768694e310bae54e29",
    "e1a3918f88309602f590d24fb60e3f84667a87be278656f91eb3daffc1f2272b",
    "78c55c6cd01bf36b56c8ae6df9fe9920756f7e8d11fc689de1f6cbad75a5b828",
    "6c31aa3de0473e65125b2a54bf2740cc11c7c947cfb5d7ef21343b8a74a83d91",
    "1822116d8ccca904303ac9fda759e4ec90a36a97aca7076c335c6167dab4f2ad",
];

pub(super) fn validated_bundle(runtime: &Path, target: &Path) -> Result<PathBuf> {
    let file = runtime.join("components/gameplay/live69/Payload.dll");
    ensure!(hash(&file).context("未能读取随包玩法组件，请完整解压新版 BRT")? == SHA,
        "随包玩法组件校验失败，请重新完整解压");
    ensure!(hash(&target.join(crate::core::GAME_EXE))? == RETAIL,
        "本包支持 Steam Build 14530908，请核对《边境》安装版本");
    Ok(file)
}

pub(super) fn inspect(target: &Path) -> Result<Option<String>> {
    let dest = target.join("Payload.dll");
    let meta = match fs::symlink_metadata(&dest) {
        Err(e) if e.kind() == io::ErrorKind::NotFound => return Ok(None),
        other => other?,
    };
    ensure!(!linked(&meta) && meta.is_file(), "玩法组件路径无效");
    Ok(Some(hash(&dest)?))
}

pub(super) fn is_known(digest: &str) -> bool {
    digest == SHA || UPGRADABLE.contains(&digest)
}

pub(super) fn ensure_stopped() -> Result<()> {
    ensure!(crate::core::process::runtime_image_pids(&[crate::core::GAME_EXE, "ProjectReboundServerLauncher.exe"]).is_empty(),
        "请先关闭游戏和专服，再点安装社区环境");
    Ok(())
}

// 新装由 publish 创建文件；替换现有组件时保留逐字节校验的原件。
pub(super) fn finish(target: &Path, bundled: &Path, before: Option<&str>) -> Result<Option<PathBuf>> {
    let dest = target.join("Payload.dll");
    let current = inspect(target)?.context("玩法组件缺失")?;
    ensure!(current == before.unwrap_or(SHA), "安装期间原组件被更改");
    if current == SHA { return Ok(None); }
    ensure_stopped()?;
    let backups = target.join(".brt-payload-backups");
    if !backups.try_exists()? { fs::create_dir(&backups)?; }
    ensure!(!linked(&fs::symlink_metadata(&backups)?) && backups.is_dir(), "备份目录无效");
    let id = Uuid::new_v4();
    let dir = backups.join(format!("brt-install-{id}"));
    fs::create_dir(&dir)?;
    let backup = dir.join("Payload.dll");
    let temp = target.join(format!(".brt-install-{id}.tmp"));
    let result = (|| -> Result<()> {
        let mut out = fs::File::create_new(&temp)?;
        io::copy(&mut fs::File::open(bundled)?, &mut out)?;
        out.sync_all()?;
        drop(out);
        ensure!(hash(&temp)? == SHA && hash(&dest)? == current, "安装期间组件校验失败");
        let wide = |p: &Path| p.as_os_str().encode_wide().chain(Some(0)).collect::<Vec<u16>>();
        let (old, new, save) = (wide(&dest), wide(&temp), wide(&backup));
        unsafe { ReplaceFileW(PCWSTR(old.as_ptr()), PCWSTR(new.as_ptr()), PCWSTR(save.as_ptr()), REPLACE_FILE_FLAGS(0), None, None) }
            .context("无法替换玩法组件，请退出游戏后重试")?;
        ensure!(hash(&dest)? == SHA && hash(&backup)? == current, "安装回读失败，旧版备份位于 {}", dir.display());
        Ok(())
    })();
    let _ = fs::remove_file(&temp);
    if result.is_err() { let _ = fs::remove_dir(&dir); } // 仅移除空目录，保留任何备份。
    result?;
    Ok(Some(backup))
}
