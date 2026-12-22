//! Restoring the root subvolume from an image while keeping accounts and /home.
mod accounts;
mod boot;
mod run;

pub(crate) use boot::deploy_boot_and_recovery_kernels;
pub(crate) use run::{run_restoration, NO_LOCAL_IMAGE};
