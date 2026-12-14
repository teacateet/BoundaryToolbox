//! 本机单人房的一次性档案凭据。原作大厅、游戏参数和就绪文件均不接收密钥。
use crate::core::local_profile::room_attestation;
use anyhow::Result;
use sha2::{Digest, Sha256};
use std::process::Command;
use uuid::Uuid;
use windows::Win32::Security::Cryptography::{BCRYPT_USE_SYSTEM_PREFERRED_RNG, BCryptGenRandom};
pub(in crate::core) use crate::core::local_profile::legacy_client::active_owner;

const ROOM: &str = "BRT_LOCAL_SPAWN_ROOM";
const TOKEN: &str = "BRT_LOCAL_SPAWN_TOKEN";
const POSTMATCH_ENV: &str = "BRT_LOCAL_POSTMATCH";

pub(in crate::core) fn clear(cmd: &mut Command) {
    cmd.env_remove("BRT_PARTY_CONFIG").env_remove("BRT_SHARED_ROOM").env_remove(ROOM)
        .env_remove(TOKEN)
        .env_remove(POSTMATCH_ENV)
        .env_remove(crate::core::local_profile::RULES_ENV)
        .env_remove("BRT_SPAWN_ROOMS")
        .env_remove(room_attestation::ENV);
}

pub(in crate::core) struct Grant {
    room: String,
    token: String,
    verifier: String,
    owner: String,
    signature: String,
    members: Option<Vec<String>>,
}

impl Grant {
    pub(in crate::core) fn issue(
        choice: Uuid,
        owner: String,
        run: &str,
        signer: &[u8; 32],
    ) -> Result<Self> {
        let mut key = [0u8; 32];
        unsafe {
            BCryptGenRandom(None, &mut key, BCRYPT_USE_SYSTEM_PREFERRED_RNG).ok()?;
        }
        let verifier = format!("{:x}", Sha256::digest(key));
        let token = key.iter().map(|b| format!("{b:02x}")).collect();
        let signature = room_attestation::sign(signer, run, &choice.to_string(), &owner, &verifier);
        Ok(Self {
            room: format!("pve-{choice}"),
            token,
            verifier,
            owner,
            signature,
            members: None,
        })
    }

    pub(in crate::core) fn restrict(mut self, run: &str, choice: Uuid, signer: &[u8;32], mut members: Vec<String>) -> Result<Self> {
        use hmac::{Hmac, Mac};
        members.sort();
        anyhow::ensure!((2..=10).contains(&members.len()) && members.windows(2).all(|w| w[0]!=w[1]) &&
            members.iter().all(|id| id.len()==17 && id.parse::<u64>().is_ok_and(|n| (76561197960265729..=76561202255233023).contains(&n))), "无效的对局成员");
        let mut mac=Hmac::<Sha256>::new_from_slice(signer)?;
        mac.update(format!("brt-shared-room-v1\n{run}\n{choice}\n{}\n{}\n{}",self.owner,self.verifier,members.join(",")).as_bytes());
        self.signature=mac.finalize().into_bytes().iter().map(|b|format!("{b:02x}")).collect();
        self.members=Some(members);
        Ok(self)
    }

    // 固定房走 attach，共享房有成员名单。仅单人自动房启用完整的本机结算。
    pub(in crate::core::runtime_ops) fn attach_auto_room(&self, cmd: &mut Command) {
        self.attach(cmd);
        if self.members.is_none() {
            cmd.env(POSTMATCH_ENV, "1");
        }
    }

    pub(in crate::core) fn attach(&self, cmd: &mut Command) {
        if self.members.is_some() { cmd.env("BRT_SHARED_ROOM","1"); }
        cmd.env(ROOM, &self.room).env(TOKEN, &self.token);
    }

    // 固定房没有自动匹配的控制连接，签名额外绑定启动器 PID；只落盘校验值。
    pub(in crate::core) fn fixed_proof(&self, pid: u32, signer: &[u8; 32]) -> serde_json::Value {
        let run = format!("fixed-v1:{pid}");
        let signature = room_attestation::sign(signer, &run, &self.room[4..], &self.owner, &self.verifier);
        serde_json::json!({"pid":pid, "owner":self.owner, "verifier":self.verifier, "signature":signature})
    }

    // 校验值经原有已核验的控制连接返回，绝不把可重放的 bearer 给大厅。
    pub(in crate::core) fn proof(&self) -> serde_json::Value {
        let mut value=serde_json::json!({"verifier": self.verifier, "owner": self.owner, "signature": self.signature});
        if let Some(ids)=&self.members { value["members"]=serde_json::json!(ids); }
        value
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn postmatch_only_for_solo_auto_rooms() -> Result<()> {
        let mut grant = Grant::issue(Uuid::new_v4(), "76561197960265730".into(), "test", &[0; 32])?;
        let postmatch = |grant: &Grant, auto: bool| {
            let mut cmd = Command::new("unused");
            cmd.env(POSTMATCH_ENV, "1").env(crate::core::local_profile::RULES_ENV, "private");
            clear(&mut cmd);
            if auto { grant.attach_auto_room(&mut cmd); } else { grant.attach(&mut cmd); }
            let vars = cmd.get_envs().collect::<std::collections::HashMap<_, _>>();
            assert_eq!(vars[std::ffi::OsStr::new(crate::core::local_profile::RULES_ENV)], None);
            vars[std::ffi::OsStr::new(POSTMATCH_ENV)] == Some(std::ffi::OsStr::new("1"))
        };
        assert!(postmatch(&grant, true));
        assert!(!postmatch(&grant, false));
        grant.members = Some(vec![grant.owner.clone(), "76561197960265731".into()]);
        assert!(!postmatch(&grant, true));
        Ok(())
    }
}
