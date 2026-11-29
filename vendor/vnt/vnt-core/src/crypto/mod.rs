use crate::protocol::ip_packet_protocol::{MsgType, NetPacket};
use std::io;

// BRT 的游戏数据只由 Quinn 加密。旧调用边界必须报错，不能明文透传。
#[derive(Clone)]
pub(crate) struct PacketCrypto;
impl PacketCrypto {
    pub(crate) fn key_sign(s: &str) -> String {
        // 仅作中继登记标签，不是数据加密密钥或握手认证。
        let mut hash = ring::digest::Context::new(&ring::digest::SHA256);
        hash.update(b"BRT-ROOM3-REGISTRATION");
        hash.update(s.as_bytes());
        hex::encode(&hash.finish().as_ref()[..16])
    }
    pub(crate) fn require_quic<B: AsRef<[u8]>>(pkt: &NetPacket<B>) -> io::Result<()> {
        if pkt.msg_type()? == MsgType::Quic && !pkt.is_gateway() && !pkt.is_compressed() && !pkt.is_fec() {
            Ok(())
        } else {
            Err(Self::unsupported())
        }
    }
    fn unsupported() -> io::Error {
        io::Error::new(io::ErrorKind::Unsupported, "BRT rooms require authenticated QUIC")
    }
    pub(crate) fn encrypt_reserve(&self) -> usize { 0 }
    pub(crate) fn encrypt_in_place<B>(&self, _pkt: &mut NetPacket<B>) -> io::Result<()> {
        Err(Self::unsupported())
    }
    pub(crate) fn decrypt_in_place<B>(&self, _pkt: &mut NetPacket<B>) -> io::Result<()> {
        Err(Self::unsupported())
    }
}
