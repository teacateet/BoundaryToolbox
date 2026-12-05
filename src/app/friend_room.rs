//! 玩家点复制或加入后才建临时组网；不读写高级网络的服务器、密码或端口。
use super::*;
use std::net::SocketAddrV4;
use std::time::{Duration, Instant};
use uuid::Uuid;

const WAIT: Duration = Duration::from_secs(45);
// VNT 2 上游 README 的公共体验服；好友双方使用同一服务，邀请不能指定其他地址。
const FRIEND_SERVER: &str = "vnt2.rustvnt.com:29872";

#[derive(Clone, Copy, PartialEq, Eq)]
enum Side {
    Host(u16),
    Guest(SocketAddrV4),
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Ready {
    Share(friend_invite::Invite),
    Join(SocketAddrV4),
}

pub(super) struct FriendSession {
    // 同一邀请可重试；每次尝试有独立标识，取消后的旧快照不能启动游戏或写剪贴板。
    attempt: Uuid,
    room: Uuid,
    side: Side,
    waiting: Option<Instant>,
    transport: VntSession,
    host_ip: Option<Ipv4Addr>,
    pin: [u8;32],
}

fn network_options(room: Uuid, side: Side) -> VntLaunchOptions {
    use sha2::{Digest, Sha256};
    // 邀请持有者可进房，仅向中转登记派生的房号。已有的手动组网密码不会被复制。
    let fingerprint = format!("{:x}", Sha256::new().chain_update(b"BRT-ROOM3-RELAY").chain_update(room.as_bytes()).finalize());
    VntLaunchOptions {
        identity: None,
        server_text: std::env::var("BRT_ROOM_RELAY").unwrap_or_else(|_| FRIEND_SERVER.into()),
        username: match side {
            Side::Host(_) => "BRT Host",
            Side::Guest(_) => "BRT Guest",
        }
        .into(),
        network_code: fingerprint[..32].to_owned(),
        password: room.simple().to_string(),
        no_tun: true,
        shared_game_port: match side { Side::Host(port) => Some(port), Side::Guest(_) => None },
        port_mapping_host: match side {
            Side::Guest(peer) => Some(peer),
            Side::Host(_) => None,
        },
        compress: false,
        rtx: false,
        no_punch: true,
    }
}

fn online_nodes(s: &vnt_platform::VntSnapshot) -> Option<i32> {
    if !s.running || s.busy { return None; }
    let own = vnt_controller::room::own_ip(&s.virtual_ip)?;
    let mut ips = std::collections::HashSet::from([own]);
    for p in &s.peers {
        if p.online && let Some(ip) = vnt_controller::room::own_ip(&p.address) { ips.insert(ip); }
    }
    i32::try_from(ips.len()).ok()
}

impl FriendSession {
    pub(super) fn revoke_game(&self) {self.transport.unshare_room();}
    fn observe(&mut self, snapshot: &vnt_platform::VntSnapshot) -> Option<Ready> {
        // 即使后台仍在重连，也绝不复用上一次的虚拟地址。
        self.host_ip = if snapshot.running && !snapshot.busy {
            vnt_controller::room::own_ip(&snapshot.virtual_ip).filter(Ipv4Addr::is_private)
        } else {
            None
        };
        let own = self.host_ip?;
        self.waiting?;
        let result = match self.side {
            Side::Host(port) => Ready::Share(friend_invite::Invite::Friend {
                room: self.room,
                pin:self.pin,
                peer: SocketAddrV4::new(own, port),
            }),
            Side::Guest(peer) => {
                if snapshot.authenticated_game_host != Some(*peer.ip()) || own == *peer.ip()
                    || !snapshot
                        .peers
                        .iter()
                        .any(|p| p.online && p.address.parse::<Ipv4Addr>().ok() == Some(*peer.ip()))
                {
                    return None;
                }
                let (no_adapter, mapped_host) = self.transport.game_route();
                Ready::Join(vnt_controller::room::game_target(peer, no_adapter, mapped_host).ok()?)
            }
        };
        self.waiting = None;
        Some(result)
    }
}

impl AppController {
    pub(super) fn grant_friend_game(&mut self) -> anyhow::Result<()> {
        let (target, port) = self.active_fixed_room.as_ref()
            .ok_or_else(|| anyhow::anyhow!("房间已关闭"))?;
        let session = self.friend_room.as_mut()
            .filter(|room| room.side == Side::Host(*port) && room.host_ip.is_some())
            .ok_or_else(|| anyhow::anyhow!("房主连接已改变"))?;
        session.transport.share_owned_room(target.clone(), *port)
    }

    fn friend_notice(&self, zh: &'static str, en: &'static str, ja: &'static str) {
        self.ui.set_friend_room_notice(self.tr(zh, en, ja).into());
    }

    pub(super) fn close_friend_transport(&mut self) {
        if let Some(room)=&self.friend_room {room.transport.unshare_room();}
        self.ui.set_friend_online_nodes(-1);
        self.friend_room = None;
        self.ui.set_friend_room_working(false);
        self.ui.set_friend_room_connected(false);
    }

    fn close_friend_connection(&mut self) {
        self.clear_public_listing();
        self.close_friend_transport();
    }

    pub(super) fn disconnect_friend_room(&mut self) {
        if self.friend_room.is_some() {
            self.close_friend_connection();
            self.friend_notice(
                "好友连接已断开。需要时可重新复制或加入邀请。",
                "Disconnected. Copy or join an invite to reconnect.",
                "切断しました。招待のコピーまたは参加で再接続できます。",
            );
        }
    }

    pub(super) fn close_friend_host(&mut self) {
        if let Some(session) = &self.vnt_session { session.unshare_room(); }
        if self
            .friend_room
            .as_ref()
            .is_some_and(|r| matches!(r.side, Side::Host(_)))
        {
            self.close_friend_connection();
            self.ui.set_friend_room_notice("".into());
        }
    }

    fn can_start_friend_network(&mut self) -> bool {
        if self.vnt_session.is_some()
            || self.vnt_restart_after_stop.is_some()
            || self.ui.get_vnt_busy()
            || self.ui.get_vnt_running()
        {
            self.friend_notice(
                "已有高级组网。使用「高级选项」里的组网邀请，或自行断开后再用好友邀请。",
                "Custom network is active. Use its invite under More, or disconnect it first.",
                "詳細ネットワークに接続中です。「詳細」から招待するか、先に切断してください。",
            );
            return false;
        }
        true
    }

    fn begin_friend_network(&mut self, room: Uuid, side: Side, guest_pin:Option<[u8;32]>) {
        let attempt = Uuid::new_v4();
        let tx = self.tx.clone();
        let sink = Arc::new(move |event| {
            let _ = tx.send(AppMessage::FriendRoomEvent(attempt, event));
        });
        let mut options = network_options(room, side);
        let (identity,pin)=match (side,guest_pin) {
            (Side::Host(_),None)=>match vnt_ipc::tls::HostIdentity::generate(){Ok(host)=>{let pin=host.fingerprint();(vnt_ipc::tls::RoomIdentity::Host(host),pin)},Err(e)=>{self.friend_error(&e.to_string());return;}},
            (Side::Guest(_),Some(pin))=>(vnt_ipc::tls::RoomIdentity::Guest(pin),pin),
            _=>{self.friend_error("邀请缺少房主证书指纹");return;}
        };
        options.identity=Some(identity);
        // 建立组网不授予转发；交付邀请或 Steam 确认公开时重新核对专服。
        options.shared_game_port = None;
        match VntSession::start(options, sink) {
            Ok(transport) => {
                self.friend_room = Some(FriendSession {
                    pin,
                    attempt,
                    room,
                    side,
                    waiting: Some(Instant::now() + WAIT),
                    transport,
                    host_ip: None,
                });
                self.ui.set_friend_room_working(true);
                self.ui.set_friend_room_connected(true);
                match side {
                    Side::Host(_) if self.public_rooms.preparing => self.friend_notice(
                        "正在为公开房间准备游戏连接。", "Preparing the public room connection.", "公開ルームの接続を準備中です。"),
                    Side::Host(_) => self.friend_notice(
                        "正在准备好友邀请，完成后会自动复制。",
                        "Preparing the invite. It will be copied when ready.",
                        "招待を準備中。完了後にコピーします。",
                    ),
                    Side::Guest(_) => self.friend_notice(
                        "正在连接好友房，验证房主的游戏连接后会自动进入。",
                        "Connecting. The game opens after the secure host connection is ready.",
                        "接続中。ホストを確認したらゲームを開始します。",
                    ),
                }
            }
            Err(e) => self.friend_error(&e.to_string()),
        }
    }

    pub(super) fn share_friend_room(&mut self) {
        let Some(port) = self.open_room_port() else {
            return;
        };
        if self.ui.get_friend_room_working() {
            return;
        }
        if let Some(r) = self.friend_room.as_mut() {
            if r.side != Side::Host(port) {
                self.friend_notice(
                    "请先断开当前好友连接，再分享这间房。",
                    "Disconnect the current friend session first.",
                    "先に現在のフレンド接続を切断してください。",
                );
            } else if let Some(ip) = r.host_ip {
                let invite = friend_invite::Invite::Friend {
                    room: r.room,
                    pin:r.pin,
                    peer: SocketAddrV4::new(ip, port),
                };
                self.finish_friend_share(invite);
            } else {
                r.waiting = Some(Instant::now() + WAIT);
                self.ui.set_friend_room_working(true);
                self.friend_notice(
                    "正在重新连接，完成后会复制邀请。",
                    "Reconnecting. The invite will be copied when ready.",
                    "再接続後に招待をコピーします。",
                );
            }
        } else if self.can_start_friend_network() {
            self.begin_friend_network(Uuid::new_v4(), Side::Host(port),None);
        }
    }

    pub(super) fn join_friend_room(&mut self, room: Uuid, peer: SocketAddrV4,pin:[u8;32]) {
        if self.active_fixed_room.is_some() || self.fixed_room_start.is_some() {
            self.friend_notice(
                "你正在开房。请先停止自己的房间，再加入朋友。",
                "Stop your own room before joining a friend.",
                "自分のルームを停止してから参加してください。",
            );
            return;
        }
        if let Some(r) = self.friend_room.as_mut() {
            if r.room != room || r.side != Side::Guest(peer) || r.pin != pin {
                self.friend_notice(
                    "已有好友连接。请先点「断开好友连接」，再加入新邀请。",
                    "Disconnect your friend session before joining another invite.",
                    "別の招待を使用するには先にフレンド接続を切断してください。",
                );
                return;
            }
            if r.waiting.is_none() {
                r.waiting = Some(Instant::now() + WAIT);
                self.ui.set_friend_room_working(true);
            }
            self.friend_notice(
                "正在确认房主在线，随后进入游戏。",
                "Waiting for the host before entering the game.",
                "ホストを確認してゲームに参加します。",
            );
            return;
        }
        if !self.can_start_friend_network() {
            return;
        }
        if let Err(e) = self.require_target() {
            self.show_error_dialog(
                self.tr("加入好友", "Join a friend", "フレンドに参加"),
                &format!("{e:#}"),
            );
            return;
        }
        // 房客的回环入口仅由本次映射占用。不终止或更改占用该端口的进程。
        if std::net::UdpSocket::bind(vnt_controller::room::LOCAL_GAME_ENTRY).is_err() {
            self.friend_notice("加入入口已占用。请先关闭本机旧房间或联机程序，再点「粘贴并加入」。",
                "Join port is in use. Close the old local room or network app, then paste the invite again.",
                "参加用ポートが使用中です。古いルームや通信アプリを閉じてから再度参加してください。");
            return;
        }
        self.begin_friend_network(room, Side::Guest(peer),Some(pin));
    }

    fn finish_friend_share(&mut self, invite: friend_invite::Invite) {
        if self.public_rooms.awaiting_confirmation() { return; }
        if self.public_rooms.preparing {
            self.start_public_listing(invite);
            return;
        }
        if let Err(e) = self.grant_friend_game() {
            self.friend_error(&e.to_string());
            return;
        }
        if let Err(e) = servers::copy_text_to_clipboard(self.ui.window(), &invite.to_string()) {
            self.close_friend_connection();
            self.friend_notice(
                "剪贴板正在使用，请再点一次「复制好友邀请」。",
                "Clipboard is busy. Click Copy friend invite again.",
                "クリップボードを使用中です。もう一度コピーしてください。",
            );
            self.show_error_dialog(
                self.tr("复制邀请失败", "Could not copy invite", "コピー失敗"),
                &e.to_string(),
            );
        } else {
            self.friend_notice(
                "邀请已复制。发给朋友，然后点「进入房间」。",
                "Invite copied. Send it to your friend, then enter the room.",
                "招待をコピーしました。フレンドに送ってルームに入ってください。",
            );
        }
    }

    fn friend_error(&mut self, cause: &str) {
        self.close_friend_connection();
        self.friend_notice("好友连接未成功。确认房间仍开着，再试一次；同一 Wi-Fi 可改用局域网邀请。",
            "Connection failed. Check the room and retry, or use a LAN invite on the same Wi-Fi.", "接続できません。ルームを確認して再試行するか、同じ Wi-Fi では LAN 招待を使ってください。");
        self.show_error_dialog(
            self.tr(
                "好友房连接失败",
                "Friend room connection failed",
                "接続できません",
            ),
            cause,
        );
    }

    pub(super) fn check_friend_timeout(&mut self) {
        if self
            .friend_room
            .as_ref()
            .and_then(|r| r.waiting)
            .is_some_and(|until| Instant::now() >= until)
        {
            self.close_friend_connection();
            self.friend_notice("连接超时。请确认房主仍开着房间和工具箱，再重试；同一 Wi-Fi 可用局域网邀请。",
                "Timed out. Ask the host to keep the room and toolbox open, then retry. On the same Wi-Fi use a LAN invite.",
                "接続がタイムアウトしました。ホストのルームとツールを確認して再試行してください。同じ Wi-Fi では LAN 招待も使えます。");
        }
    }

    pub(super) fn friend_event(&mut self, attempt: Uuid, event: VntEvent) {
        self.check_friend_timeout();
        let Some(r) = self.friend_room.as_mut().filter(|r| r.attempt == attempt) else {
            return;
        };
        match event {
            VntEvent::Snapshot(s) => {
                let previous_host_ip = r.host_ip;
                // 已交付房主地址变化或连接失效时必须关闭旧会话，即使 UI 正忙。
                if matches!(r.side, Side::Host(_)) && previous_host_ip.is_some()
                    && (!s.running || s.busy || vnt_controller::room::own_ip(&s.virtual_ip) != previous_host_ip) {
                    self.disconnect_friend_room();
                    return;
                }
                self.ui.set_friend_online_nodes(online_nodes(&s).unwrap_or(-1));
                if self.ui.get_busy() {
                    return;
                }
                match r.observe(&s) {
                    Some(Ready::Share(invite)) => {
                        self.ui.set_friend_room_working(false);
                        if let friend_invite::Invite::Friend { peer, .. } = invite {
                            if self.open_room_port() == Some(peer.port()) {
                                self.finish_friend_share(invite);
                            }
                        }
                    }
                    Some(Ready::Join(endpoint)) => {
                        self.ui.set_friend_room_working(false);
                        self.friend_notice(
                            "已连上房主，正在启动游戏。",
                            "Host connected. Starting the game.",
                            "ホストに接続しました。ゲームを開始します。",
                        );
                        self.start_launch(LaunchMode::Join(endpoint));
                    }
                    None => {
                        if self.public_rooms.advertising() && r.host_ip != previous_host_ip {
                            self.disconnect_friend_room();
                        }
                    }
                }
            }
            VntEvent::Failed(e) | VntEvent::Stopped(e) => self.friend_error(&e),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    fn session(room: Uuid, side: Side) -> FriendSession {
        FriendSession {
            pin:[17;32],
            attempt: Uuid::new_v4(),
            room,
            side,
            waiting: Some(Instant::now() + WAIT),
            transport: VntSession::without_network(&network_options(room, side)),
            host_ip: None,
        }
    }
    fn snapshot(own: &str, guest_view: &[(&str, bool)]) -> vnt_platform::VntSnapshot {
        vnt_platform::VntSnapshot {
            running: true,
            virtual_ip: own.into(),
            peers: guest_view
                .iter()
                .map(|(ip, online)| vnt_platform::VntPeer {
                    name: String::new(),
                    address: ip.to_string(),
                    detail: String::new(),
                    online: *online,
                })
                .collect(),
            ..vnt_platform::idle_snapshot()
        }
    }

    #[test]
    fn friend_device_count_deduplicates_self_and_excludes_offline() {
        let mut s = snapshot("10.42.0.2/24", &[("10.42.0.2", true), ("10.42.0.9", true),
            ("10.42.0.9", true), ("10.42.0.8", false), ("", false)]);
        assert_eq!(online_nodes(&s), Some(2));
        s.busy = true;
        assert_eq!(online_nodes(&s), None);
    }
    #[test]
    fn friend_invite_waits_for_room_ip_and_selected_peer_then_enters_only_once() {
        let key = Uuid::new_v4();
        let mut host = session(key, Side::Host(18777));
        assert_eq!(host.observe(&snapshot("-", &[])), None);
        let Ready::Share(invite) = host.observe(&snapshot("10.193.43.8/24", &[])).unwrap() else {
            panic!()
        };
        let Some(friend_invite::Invite::Friend { room, peer,.. }) =
            friend_invite::Invite::parse(&invite.to_string())
        else {
            panic!()
        };
        assert_eq!(peer.port(), 18777);
        assert_eq!(host.observe(&snapshot("10.193.43.8/24", &[])), None);
        let host_opts = network_options(key, Side::Host(18777));
        let guest_opts = network_options(room, Side::Guest(peer));
        assert_eq!(host_opts.server_text, std::env::var("BRT_ROOM_RELAY").unwrap_or_else(|_| FRIEND_SERVER.into()));
        assert_eq!(host_opts.shared_game_port, Some(18777));
        assert_eq!(guest_opts.shared_game_port, None);
        assert_eq!(guest_opts.server_text, host_opts.server_text);
        assert_eq!(guest_opts.network_code, host_opts.network_code);
        assert_eq!(guest_opts.password, host_opts.password);
        assert_ne!(host_opts.password, host_opts.network_code);
        assert!(host_opts.no_tun && guest_opts.no_tun && host_opts.port_mapping_host.is_none());
        assert_ne!(
            network_options(Uuid::new_v4(), Side::Host(18777)).network_code,
            guest_opts.network_code
        );
        let mut guest = session(room, Side::Guest(peer));
        assert_eq!(
            guest.observe(&snapshot(
                "10.193.43.6",
                &[("10.193.43.8", false), ("10.193.43.7", true)]
            )),
            None
        );
        assert_eq!(
            guest.observe(&snapshot("10.193.43.8", &[("10.193.43.8", true)])),
            None
        );
        let mut ready = snapshot("10.193.43.6", &[("10.193.43.8", true)]);
        assert_eq!(guest.observe(&ready), None);
        ready.authenticated_game_host = Some(Ipv4Addr::new(10, 193, 43, 7));
        assert_eq!(guest.observe(&ready), None);
        ready.authenticated_game_host = Some(*peer.ip());
        assert_eq!(
            guest.observe(&ready),
            Some(Ready::Join(vnt_controller::room::LOCAL_GAME_ENTRY))
        );
        assert_eq!(guest.observe(&ready), None);
    }

    #[test]
    fn stale_callbacks_and_timeout_do_not_enter_another_friend_room_or_change_custom_settings()
    -> Result<()> {
        use slint::platform::software_renderer::{MinimalSoftwareWindow, RepaintBufferType};
        use slint::platform::{Platform, WindowAdapter};
        struct Offscreen(Rc<MinimalSoftwareWindow>);
        impl Platform for Offscreen {
            fn create_window_adapter(
                &self,
            ) -> std::result::Result<Rc<dyn WindowAdapter>, slint::PlatformError> {
                Ok(self.0.clone())
            }
        }
        slint::platform::set_platform(Box::new(Offscreen(MinimalSoftwareWindow::new(
            RepaintBufferType::NewBuffer,
        ))))?;
        let ui = AppWindow::new()?;
        ui.set_page(2);
        let controller = AppController::new(ui.clone_strong())?;
        let mut app = controller.borrow_mut();
        app.stop_background.store(true, Ordering::Relaxed);
        ui.set_vnt_network_code("private-existing-code".into());
        ui.set_vnt_password("private-existing-password".into());
        ui.set_vnt_server_text("127.0.0.1:32100".into());
        ui.set_vnt_running(true);
        let key = Uuid::new_v4();
        let peer: SocketAddrV4 = "10.193.43.8:18777".parse()?;
        app.join_friend_room(key, peer,[17;32]);
        assert!(app.friend_room.is_none() && ui.get_vnt_running());
        ui.set_vnt_running(false);
        let first = session(key, Side::Guest(peer));
        let old = first.attempt;
        app.friend_room = Some(first);
        app.disconnect_friend_room();
        let second = session(key, Side::Guest(peer));
        let active = second.attempt;
        app.friend_room = Some(second);
        ui.set_friend_room_working(true);
        app.friend_event(
            old,
            VntEvent::Snapshot(snapshot("10.193.43.6", &[("10.193.43.8", true)])),
        );
        assert_eq!(app.friend_room.as_ref().unwrap().attempt, active);
        assert!(ui.get_friend_room_working() && !ui.get_busy());
        app.friend_room.as_mut().unwrap().waiting = Some(Instant::now());
        app.friend_event(
            active,
            VntEvent::Snapshot(snapshot("10.193.43.6", &[("10.193.43.8", true)])),
        );
        assert!(app.friend_room.is_none() && !ui.get_friend_room_working() && !ui.get_busy());
        let failed = session(key, Side::Guest(peer));
        let failed_id = failed.attempt;
        app.friend_room = Some(failed);
        app.friend_event(
            failed_id,
            VntEvent::Failed("fixture registration failed".into()),
        );
        assert!(app.friend_room.is_none() && ui.get_app_dialog_error() && !ui.get_busy());
        assert_eq!(ui.get_vnt_network_code().as_str(), "private-existing-code");
        assert_eq!(ui.get_vnt_password().as_str(), "private-existing-password");
        assert_eq!(ui.get_vnt_server_text().as_str(), "127.0.0.1:32100");
        // Steam 目录启动前房间已关闭：不能残留可用的房主会话或公开状态。
        app.friend_room = Some(session(key, Side::Host(18777)));
        app.public_rooms.preparing = true;
        app.start_public_listing(friend_invite::Invite::Friend { room: key, peer, pin: [17; 32] });
        assert!(app.friend_room.is_none());
        assert!(!app.public_rooms.preparing && !app.public_rooms.advertising());
        // 取消公开不能保留可供下一次私人分享复用的旧凭据。
        app.friend_room = Some(session(key, Side::Host(18777)));
        app.public_rooms.preparing = true;
        app.clear_public_listing();
        assert!(app.friend_room.is_none());
        app.friend_event(old, VntEvent::Snapshot(snapshot("10.193.43.8", &[])));
        assert!(app.friend_room.is_none());
        // UI 正忙时也要处理已交付房间的地址失效。
        let mut host_session = session(key, Side::Host(18777));
        host_session.host_ip = Some(*peer.ip());
        let host_attempt = host_session.attempt;
        app.friend_room = Some(host_session);
        ui.set_busy(true);
        app.friend_event(host_attempt, VntEvent::Snapshot(vnt_platform::idle_snapshot()));
        assert!(app.friend_room.is_none());
        Ok(())
    }

    // 只在显式启动此测试时联网；可选内置服务或本机测试服务器，不接受其他远端地址。
    #[test]
    #[ignore = "set BRT_TEST_FRIEND_SERVER to a loopback VNTS, builtin, or builtin-relay"]
    fn two_real_clients_exchange_game_udp_through_an_invite() -> Result<()> {
        use anyhow::Context;
        use std::net::UdpSocket;
        let selector = std::env::var("BRT_TEST_FRIEND_SERVER")?;
        let (local_server, relay_only) = match selector.as_str() {
            "builtin" => (None, false),
            "builtin-relay" => (None, true),
            address => {
                let address: SocketAddrV4 = address.parse()?;
                anyhow::ensure!(address.ip().is_loopback());
                (Some(address), false)
            }
        };
        let key = Uuid::new_v4();
        let game = UdpSocket::bind((Ipv4Addr::LOCALHOST, 0))?;
        game.set_read_timeout(Some(Duration::from_secs(18)))?;
        let port = game.local_addr()?.port();
        let host_id=vnt_ipc::tls::HostIdentity::generate()?;
        let start = |room, side,pin| -> Result<(FriendSession, Receiver<VntEvent>)> {
            let mut o = network_options(room, side);
            o.identity=Some(match side {Side::Host(_)=>vnt_ipc::tls::RoomIdentity::Host(host_id.clone()),Side::Guest(_)=>vnt_ipc::tls::RoomIdentity::Guest(pin)});
            if let Some(address) = local_server {
                o.server_text = address.to_string();
            }
            if relay_only {
                // 模拟无法点对点打洞的网络；游戏流量只能由内置公网服务转发。
                o.no_punch = true;
            }
            let (tx, rx) = unbounded();
            let transport = VntSession::start(
                o,
                Arc::new(move |e| {
                    let _ = tx.send(e);
                }),
            )?;
            Ok((
                FriendSession {
                    pin,
                    attempt: Uuid::new_v4(),
                    room,
                    side,
                    transport,
                    waiting: Some(Instant::now() + WAIT),
                    host_ip: None,
                },
                rx,
            ))
        };
        let ready = |s: &mut FriendSession, rx: Receiver<VntEvent>| -> Result<Ready> {
            let end = Instant::now() + WAIT;
            loop {
                match rx.recv_deadline(end)? {
                    VntEvent::Snapshot(snap) => {
                        if let Some(action) = s.observe(&snap) {
                            if let Side::Guest(peer) = s.side {
                                let route = snap
                                    .peers
                                    .iter()
                                    .find(|p| {
                                        p.online
                                            && p.address.parse::<Ipv4Addr>().ok()
                                                == Some(*peer.ip())
                                    })
                                    .context("missing online host")?;
                                let transport = route.detail.split(" / ").next().unwrap_or("");
                                if relay_only {
                                    anyhow::ensure!(
                                        transport == "服务器转发",
                                        "expected relay: {transport}"
                                    );
                                }
                                eprintln!("friend guest: host online; route = {transport}");
                            }
                            return Ok(action);
                        }
                    }
                    VntEvent::Failed(e) | VntEvent::Stopped(e) => bail!(e),
                }
            }
        };
        let (mut host, h) = start(key, Side::Host(port),host_id.fingerprint())?;
        let Ready::Share(invite) = ready(&mut host, h)? else {
            bail!("missing host invite")
        };
        let Some(friend_invite::Invite::Friend { room, peer,pin }) =
            friend_invite::Invite::parse(&invite.to_string())
        else {
            bail!("invalid issued invite")
        };
        anyhow::ensure!(room == key && peer.port() == port);
        eprintln!("friend host: registered; emitted invite for game port {port}");
        let (mut guest, g) = start(room, Side::Guest(peer),pin)?;
        let Ready::Join(entry) = ready(&mut guest, g)? else {
            bail!("guest has no game route")
        };
        let client = UdpSocket::bind((Ipv4Addr::LOCALHOST, 0))?;
        client.set_read_timeout(Some(Duration::from_secs(18)))?;
        let challenge = Uuid::new_v4();
        let payload = challenge.as_bytes();
        let mut buffer = [0u8; 64];
        client.send_to(payload, entry)?;
        let (n, source) = game.recv_from(&mut buffer)?;
        anyhow::ensure!(&buffer[..n] == payload);
        game.send_to(b"host-reply", source)?;
        let (n, from) = client.recv_from(&mut buffer)?;
        anyhow::ensure!(&buffer[..n] == b"host-reply" && from == std::net::SocketAddr::V4(entry));
        eprintln!("friend UDP: random payload received by host; reply received at {entry}");
        host.revoke_game();
        client.send_to(b"after-revoke",entry)?;
        game.set_read_timeout(Some(Duration::from_millis(500)))?;
        let e=game.recv_from(&mut buffer).expect_err("撤权后专服不应收到新数据");
        anyhow::ensure!(matches!(e.kind(),std::io::ErrorKind::TimedOut|std::io::ErrorKind::WouldBlock));
        eprintln!("friend UDP: no new game datagram after synchronous revoke");
        Ok(())
    }
}
