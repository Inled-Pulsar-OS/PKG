//! Multi-page flows: what happens when a utility is chosen, a disk must be
//! unlocked first, or an image has been picked.
use super::ctx::{Page, Shared};
use super::task;
use crate::backend::{find_btrfs_targets, find_encrypted_targets, launch_chroot_terminal, log_msg};
use crate::backend::models::{EncryptedTarget, RecoveryMode, UnlockCaller};
use crate::i18n::tr;

/// What `resolve_system_disk` found.
pub(crate) enum SystemDisk {
    Ready(String),
    Locked(EncryptedTarget),
    Missing,
}

/// Finds the installed system's partition. Locked LUKS volumes come first so the
/// user is asked for the passphrase before anything else happens.
pub(crate) fn resolve_system_disk() -> SystemDisk {
    let enc = find_encrypted_targets();
    if let Some(locked) = enc.iter().find(|e| !e.is_unlocked) {
        return SystemDisk::Locked(locked.clone());
    }
    if let Some(open) = enc.iter().find(|e| e.is_unlocked) {
        return SystemDisk::Ready(format!("/dev/mapper/{}", open.mapper_name));
    }
    match find_btrfs_targets().first() {
        Some(t) => SystemDisk::Ready(t.part_path.clone()),
        None => SystemDisk::Missing,
    }
}

/// Runs `f` with the installed system's partition (unlocking it first if needed).
/// `f` gets `None` when there is no Pulsar OS system on this computer.
pub(crate) fn with_system_disk(ctx: &Shared, caller: UnlockCaller, f: impl FnOnce(Option<String>) + 'static) {
    let ctx = ctx.clone();
    task::run(resolve_system_disk, move |found| match found {
        SystemDisk::Ready(p) => f(Some(p)),
        SystemDisk::Missing => f(None),
        SystemDisk::Locked(enc) => {
            log_msg(&format!("Encrypted partition {} needs its passphrase", enc.part_path));
            ask_unlock(&ctx, enc, caller);
        }
    });
}

pub(crate) fn ask_unlock(ctx: &Shared, enc: EncryptedTarget, caller: UnlockCaller) {
    ctx.state.borrow_mut().unlock = Some((enc, caller));
    ctx.show(Page::Unlock);
}

/// Continues what the user was doing once the disk is open.
pub(crate) fn after_unlock(ctx: &Shared, caller: UnlockCaller, mapper_dev: String) {
    ctx.state.borrow_mut().disk = Some(mapper_dev.clone());
    match caller {
        UnlockCaller::Chroot => {
            open_chroot(ctx, mapper_dev);
            ctx.show(Page::Utilities);
        }
        UnlockCaller::Rescue => ctx.show(Page::Rescue),
        UnlockCaller::Logs => ctx.show(Page::Logs),
        UnlockCaller::Snapshots => ctx.show(Page::Snapshots),
        UnlockCaller::Target => ctx.show(Page::Target),
    }
}

pub(crate) fn open_chroot(ctx: &Shared, part: String) {
    let ctx = ctx.clone();
    task::run(
        move || launch_chroot_terminal(&part),
        move |res| {
            if let Err(e) = res {
                log_msg(&format!("Error opening chroot terminal: {}", e));
                ctx.notify(&tr("Could not open the system terminal. See the logs."));
            }
        },
    );
}

/// Picks the restore source and goes to the target page; Back returns to `origin`.
pub(crate) fn start_restore(ctx: &Shared, mode: RecoveryMode, source: String, origin: Page) {
    {
        let mut st = ctx.state.borrow_mut();
        st.mode = mode;
        st.source = source;
        st.origin = origin;
    }
    ctx.show(Page::Target);
}

pub(crate) fn open_logs(ctx: &Shared, disk: Option<String>) {
    ctx.state.borrow_mut().disk = disk;
    ctx.show(Page::Logs);
}
