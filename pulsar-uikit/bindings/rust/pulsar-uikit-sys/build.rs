//! Finds libuikit_c. No bindgen and no pkg-config crate: the bindings are pre-generated from `uikit_c.h` by
//! `tools/gen_c_bindings.py` (a test keeps them in sync) and the library is located with the `pkg-config` tool.
//!
//! Search order:
//!   1. `UIKIT_C_LIB_DIR=<dir>`: a directory containing libuikit_c.so (a build tree or a private prefix).
//!   2. `pkg-config --libs uikit-c` (installed system package, honours PKG_CONFIG_PATH).
//!   3. plain `-luikit_c` and let the linker look in its default paths.

use std::env;
use std::process::Command;

fn main() {
    println!("cargo:rerun-if-env-changed=UIKIT_C_LIB_DIR");
    println!("cargo:rerun-if-env-changed=PKG_CONFIG_PATH");
    println!("cargo:rerun-if-changed=build.rs");

    if let Ok(dir) = env::var("UIKIT_C_LIB_DIR") {
        println!("cargo:rustc-link-search=native={dir}");
        println!("cargo:rustc-link-lib=dylib=uikit_c");
        // Only this crate's own targets get the rpath (cargo does not forward it): programs that depend on it need LD_LIBRARY_PATH=<dir> when run against a build tree.
        println!("cargo:rustc-link-arg=-Wl,-rpath,{dir}");
        return;
    }

    match Command::new("pkg-config").args(["--libs", "uikit-c"]).output() {
        Ok(out) if out.status.success() => {
            let flags = String::from_utf8_lossy(&out.stdout);
            let mut found_lib = false;
            for flag in flags.split_whitespace() {
                if let Some(dir) = flag.strip_prefix("-L") {
                    println!("cargo:rustc-link-search=native={dir}");
                } else if let Some(lib) = flag.strip_prefix("-l") {
                    println!("cargo:rustc-link-lib=dylib={lib}");
                    found_lib = true;
                }
            }
            if !found_lib {
                println!("cargo:rustc-link-lib=dylib=uikit_c");
            }
        }
        _ => {
            println!(
                "cargo:warning=pkg-config could not find uikit-c; linking -luikit_c from the default paths. \
                 Install the pulsar-uikit package, or set UIKIT_C_LIB_DIR / PKG_CONFIG_PATH."
            );
            println!("cargo:rustc-link-lib=dylib=uikit_c");
        }
    }
}
