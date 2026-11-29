use crate::context::ServerInfoCollection;
use crate::crypto::PacketCrypto;
use crate::protocol::ProtoToBytesMut;
use crate::protocol::control_message::SelectiveBroadcast;
use crate::protocol::ip_packet_protocol::{HEAD_LENGTH, MsgType, NetPacket};
use crate::protocol::transmission::TransmissionBytes;
use anyhow::{Context, bail};
use bytes::Bytes;
use std::collections::HashMap;
use std::net::Ipv4Addr;
use std::sync::Arc;
use std::time::{Duration, Instant};
use tokio::sync::mpsc::Sender;

#[derive(Clone)]
pub(crate) struct ServerOutbound {
    server_id_list: Arc<Vec<u32>>,
    sender: Arc<HashMap<u32, Sender<(Bytes, Instant)>>>,
    server_info_collection: ServerInfoCollection,
    packet_crypto: PacketCrypto,
}
impl ServerOutbound {
    pub fn new(
        sender: Arc<HashMap<u32, Sender<(Bytes, Instant)>>>,
        server_info_collection: ServerInfoCollection,
        packet_crypto: PacketCrypto,
    ) -> Self {
        let server_id_list = Arc::new(sender.keys().copied().collect());
        Self {
            server_id_list,
            sender,
            server_info_collection,
            packet_crypto,
        }
    }
    pub fn exists_route(&self, dest: &Ipv4Addr) -> bool {
        self.server_info_collection.exists_online_client_ip(dest)
    }
    pub fn server_id_list(&self) -> &Vec<u32> {
        &self.server_id_list
    }
    pub fn encrypt_reserve(&self) -> usize {
        self.packet_crypto.encrypt_reserve()
    }

    pub async fn send_to_gateway_expired(
        &self,
        server_id: u32,
        mut buf: NetPacket<TransmissionBytes>,
        expired: Duration,
    ) -> anyhow::Result<()> {
        if !self.server_info_collection.is_server_connected(server_id) {
            bail!("未连接服务器")
        }
        buf.set_gateway_flag(true);
        self.send_expired_impl(server_id, buf, expired).await
    }

    pub async fn send(
        &self,
        dest_ip: Ipv4Addr,
        buf: NetPacket<TransmissionBytes>,
    ) -> anyhow::Result<()> {
        self.send_expired(dest_ip, buf, Duration::from_secs(5))
            .await
    }
    pub async fn send_expired(
        &self,
        dest_ip: Ipv4Addr,
        buf: NetPacket<TransmissionBytes>,
        expired: Duration,
    ) -> anyhow::Result<()> {
        let Some(server_id) = self
            .server_info_collection
            .find_ip_to_server(&self.server_id_list, &dest_ip)
        else {
            bail!("not found ip route: {dest_ip}")
        };
        self.send_expired_impl(server_id, buf, expired).await
    }
    async fn send_expired_impl(
        &self,
        server_id: u32,
        mut buf: NetPacket<TransmissionBytes>,
        expired: Duration,
    ) -> anyhow::Result<()> {
        if !buf.is_gateway() {
            self.packet_crypto.encrypt_in_place(&mut buf)?;
        }
        let Some(sender) = self.sender.get(&server_id) else {
            bail!("not found server")
        };
        sender
            .send_timeout(
                (
                    buf.into_buffer().into_bytes().freeze(),
                    Instant::now() + expired,
                ),
                expired,
            )
            .await
            .context("connect server task failed")
    }

    pub async fn send_raw(&self, dest_ip: Ipv4Addr, buf: NetPacket<Bytes>) -> anyhow::Result<()> {
        PacketCrypto::require_quic(&buf)?;
        let Some(server_id) = self
            .server_info_collection
            .find_ip_to_server(&self.server_id_list, &dest_ip)
        else {
            bail!("not found ip route: {dest_ip}")
        };
        let expired = Duration::from_secs(5);
        let Some(sender) = self.sender.get(&server_id) else {
            bail!("not found server")
        };
        sender
            .send_timeout((buf.into_buffer(), Instant::now() + expired), expired)
            .await
            .context("connect server task failed")
    }
    pub async fn send_default_raw(&self, buf: NetPacket<Bytes>) -> anyhow::Result<()> {
        PacketCrypto::require_quic(&buf)?;
        let Some(server_id) = self
            .server_info_collection
            .find_connected_server(&self.server_id_list)
        else {
            bail!("not found default route")
        };
        let expired = Duration::from_secs(5);
        let Some(sender) = self.sender.get(&server_id) else {
            bail!("not found server")
        };
        sender
            .send_timeout((buf.into_buffer(), Instant::now() + expired), expired)
            .await
            .context("connect server task failed")
    }

    pub async fn send_raw_broadcast(
        &self,
        _exclude_ips: Option<Vec<Ipv4Addr>>,
        _buf: NetPacket<Bytes>,
    ) -> anyhow::Result<()> {
        bail!("BRT rooms do not send virtual-IP broadcasts")
    }
}
