//! 只读检查已安装的 Tailscale，自身地址不依赖网卡名称或物理网卡顺序。
use super::*;
use serde::Deserialize;
use std::io::Read;
use std::net::SocketAddrV4;
use std::os::windows::process::CommandExt;
use std::process::{Command, Stdio};
use std::time::Instant;
use winreg::{
    RegKey,
    enums::{HKEY_LOCAL_MACHINE, KEY_READ, KEY_WOW64_64KEY},
};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) enum StatusError {
    Missing,
    Disconnected,
    NoV4,
    Unavailable,
    Timeout,
}

#[derive(Deserialize)]
struct LocalStatus {
    #[serde(rename = "BackendState")]
    backend_state: String,
    #[serde(rename = "Self")]
    this_node: Option<Node>,
}

#[derive(Deserialize)]
struct Node {
    #[serde(rename = "Online")]
    online: bool,
    #[serde(rename = "TailscaleIPs", default)]
    ips: Option<Vec<String>>,
}

fn connected_ipv4(json: &[u8]) -> Result<Ipv4Addr, StatusError> {
    let status: LocalStatus = serde_json::from_slice(json).map_err(|_| StatusError::Unavailable)?;
    let node = status
        .this_node
        .filter(|n| n.online && status.backend_state == "Running")
        .ok_or(StatusError::Disconnected)?;
    node.ips
        .unwrap_or_default()
        .iter()
        .filter_map(|ip| ip.parse::<Ipv4Addr>().ok())
        .find(|ip| matches!(ip.octets(), [100, 64..=127, _, _]))
        .ok_or(StatusError::NoV4)
}

fn cli_path() -> Option<PathBuf> {
    // 仅从系统登记的安装目录运行 CLI。
    let key = RegKey::predef(HKEY_LOCAL_MACHINE)
        .open_subkey_with_flags(
            r"SOFTWARE\Microsoft\Windows\CurrentVersion",
            KEY_READ | KEY_WOW64_64KEY,
        )
        .ok()?;
    ["ProgramFilesDir", "ProgramFilesDir (x86)"]
        .iter()
        .filter_map(|name| key.get_value::<String, _>(name).ok())
        .map(|dir| PathBuf::from(dir).join("Tailscale").join("tailscale.exe"))
        .find(|path| path.is_absolute() && path.is_file())
}

fn query_local() -> Result<Ipv4Addr, StatusError> {
    let cli = cli_path().ok_or(StatusError::Missing)?;
    let mut child = Command::new(cli)
        .args(["status", "--json", "--peers=false"])
        .creation_flags(core::CREATE_NO_WINDOW)
        .stdin(Stdio::null())
        .stderr(Stdio::null())
        .stdout(Stdio::piped())
        .spawn()
        .map_err(|_| StatusError::Unavailable)?;
    let mut stdout = child
        .stdout
        .take()
        .expect("piped status stdout")
        .take(1024 * 1024 + 1);
    let output = thread::spawn(move || {
        let mut bytes = Vec::new();
        stdout.read_to_end(&mut bytes)?;
        Ok::<_, std::io::Error>(bytes)
    });
    let deadline = Instant::now() + Duration::from_secs(4);
    loop {
        match child.try_wait() {
            Ok(Some(status)) => {
                let json = output
                    .join()
                    .ok()
                    .and_then(Result::ok)
                    .ok_or(StatusError::Unavailable)?;
                if !status.success() || json.len() > 1024 * 1024 {
                    return Err(StatusError::Unavailable);
                }
                return connected_ipv4(&json);
            }
            Ok(None) if Instant::now() < deadline => thread::sleep(Duration::from_millis(30)),
            wait => {
                let _ = child.kill();
                let _ = child.wait();
                return Err(if wait.is_ok() {
                    StatusError::Timeout
                } else {
                    StatusError::Unavailable
                });
            }
        }
    }
}

impl AppController {
    pub(super) fn request_tailscale_address(&mut self) {
        if self.ui.get_busy() || self.ui.get_friend_room_working() {
            return;
        }
        let target = self.current_target.clone();
        let room = self.active_fixed_room.clone();
        self.ui.set_busy(true);
        self.ui.set_friend_room_notice(
            self.tr(
                "正在读取 Tailscale 连接状态…",
                "Checking Tailscale…",
                "Tailscale を確認中…",
            )
            .into(),
        );
        let tx = self.tx.clone();
        thread::spawn(move || {
            let _ = tx.send(AppMessage::TailscaleAddress {
                target,
                room,
                result: query_local(),
            });
        });
    }

    pub(super) fn finish_tailscale_address(
        &mut self,
        target: Option<PathBuf>,
        room: Option<(PathBuf, u16)>,
        result: Result<Ipv4Addr, StatusError>,
    ) {
        self.ui.set_busy(false);
        self.ui.set_friend_room_notice("".into());
        if self.ui.get_page() != 2
            || target != self.current_target
            || room != self.active_fixed_room
        {
            return;
        }
        let ip = match result {
            Ok(ip) => ip,
            Err(error) => {
                let message = match error {
                    StatusError::Missing => self.tr("请先在双方电脑安装并登录 Tailscale（tailscale.com/download/windows），加入同一网络或共享房主设备，再试一次。","Install Tailscale on both PCs (tailscale.com/download/windows), sign in and join the same tailnet or share the host device.","双方の PC に Tailscale をインストールし、同じネットワークに入るかホスト端末を共有してください。"),
                    StatusError::Disconnected => self.tr("请在 Windows 托盘打开 Tailscale，登录并连接后重试。","Sign in and connect using Tailscale in the Windows system tray, then retry.","Windows トレイの Tailscale にログインして接続後、再試行してください。"),
                    StatusError::NoV4 => self.tr("此设备没有可用的 Tailscale IPv4。请在 Tailscale 内为此设备启用 IPv4 后重试。","Enable a Tailscale IPv4 address for this device, then retry.","この端末の Tailscale IPv4 を有効にして再試行してください。"),
                    StatusError::Unavailable | StatusError::Timeout => self.tr("无法读取 Tailscale 状态。请打开官方 Tailscale 客户端，确认已连接后重试。","Open Tailscale, check that it is connected, then try again.","公式 Tailscale クライアントの接続状態を確認して再試行してください。"),
                };
                self.show_error_dialog("Tailscale", message);
                return;
            }
        };
        if room.is_none() {
            self.start_player_room(Some(fixed_room::AfterOpen::Tailscale));
        } else if let Some(port) = self.open_room_port() {
            let endpoint = SocketAddrV4::new(ip, port).to_string();
            if servers::copy_text_to_clipboard(self.ui.window(), &endpoint).is_ok() {
                self.ui.set_fixed_room_status(
                    format!(
                        "{} · {endpoint}",
                        self.tr(
                            "已复制 Tailscale 地址",
                            "Tailscale address copied",
                            "Tailscale アドレスをコピー済み"
                        )
                    )
                    .into(),
                );
            } else {
                let label = self.tr(
                    "剪贴板忙。请将此地址发给朋友",
                    "Clipboard busy. Send this address to your friend",
                    "コピーできません。このアドレスを送ってください",
                );
                self.show_error_dialog("Tailscale", &format!("{label}\n{endpoint}"));
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn uses_only_the_connected_host_and_keeps_the_actual_game_port() {
        let json = br#"{"BackendState":"Running","Self":{"Online":true,"TailscaleIPs":["fd7a:115c:a1e0::1","100.91.2.3"]},"Peer":{"x":{"TailscaleIPs":["100.99.1.1"]}}}"#;
        let ip = connected_ipv4(json).unwrap();
        let endpoint = SocketAddrV4::new(ip, 18777);
        assert_eq!(core::game_endpoint(&endpoint.to_string()), Some(endpoint));
        assert_eq!(ip.octets(), [100, 91, 2, 3]);
    }
    #[test]
    fn rejects_stale_addresses_and_ipv6_only_nodes() {
        for backend in ["NeedsLogin", "Starting", "Stopped", "NeedsMachineAuth"] {
            let json = format!(
                r#"{{"BackendState":"{backend}","Self":{{"Online":true,"TailscaleIPs":["100.90.1.1"]}}}}"#
            );
            assert_eq!(
                connected_ipv4(json.as_bytes()),
                Err(StatusError::Disconnected)
            );
        }
        assert_eq!(connected_ipv4(br#"{"BackendState":"Running","Self":{"Online":false,"TailscaleIPs":["100.100.1.1"]}}"#), Err(StatusError::Disconnected));
        assert_eq!(connected_ipv4(br#"{"BackendState":"Running","Self":{"Online":true,"TailscaleIPs":["192.168.1.5","fd7a:115c:a1e0::1"]}}"#), Err(StatusError::NoV4));
        assert_eq!(connected_ipv4(b"invalid"), Err(StatusError::Unavailable));
    }
}
