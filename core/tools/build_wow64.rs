//! Ubuntu build recipe. Pass paths as individual arguments, including DESTDIR.
use std::{
    env, fs, io,
    path::{Path, PathBuf},
    process::Command,
};

const WINE: &str = "wine-11.0.tar.xz";
const BOX: &str = "box64-v0.4.4.tar.gz";
fn allowed(name: &str, hash: &str) -> bool {
    match name {
        WINE => hash == "c07a6857933c1fc60dff5448d79f39c92481c1e9db5aa628db9d0358446e0701",
        BOX => matches!(
            hash,
            "99c6de4f509e46ab1de15df740d0e0ea338a7790efa3f67510dfbb975cc24029"
                | "8bd2236676f3805486fc420d40e74fccc2256fbf9c36569c4b842c17b00c6ce9"
        ),
        _ => false,
    }
}

fn run(cmd: &mut Command) -> io::Result<()> {
    if !cmd.status()?.success() {
        return Err(io::Error::other(format!("{:?} failed", cmd.get_program())));
    }
    Ok(())
}

fn verify(root: &Path) -> io::Result<()> {
    for name in [WINE, BOX] {
        let output = Command::new("sha256sum")
            .stdin(fs::File::open(root.join(name))?)
            .output()?;
        let line = String::from_utf8_lossy(&output.stdout);
        if !output.status.success()
            || !allowed(name, line.split_whitespace().next().unwrap_or_default())
        {
            return Err(io::Error::other(format!(
                "Unexpected source archive {name}"
            )));
        }
    }
    Ok(())
}

fn build(root: &Path, work: &Path, recipe: &Path, jobs: &str) -> io::Result<()> {
    verify(root)?;
    fs::create_dir_all(work)?;
    let work = work.canonicalize()?;
    let sources = work.join("source");
    let wine = work.join("wine-build");
    let box64 = work.join("box64-build");
    fs::create_dir_all(&sources)?;
    fs::create_dir_all(&wine)?;
    for name in [WINE, BOX] {
        run(Command::new("tar")
            .arg("-xf")
            .arg(root.join(name))
            .arg("-C")
            .arg(&sources))?;
    }
    for name in ["wine-android-image-copy.patch", "wine-unix-path.patch"] {
        run(Command::new("patch")
            .current_dir(sources.join("wine-11.0"))
            .arg("-p1")
            .stdin(fs::File::open(recipe.join(name))?))?;
    }
    run(Command::new(sources.join("wine-11.0/configure"))
        .current_dir(&wine)
        .args([
            "--prefix=/opt/aardvark/wine",
            "--enable-archs=i386,x86_64",
            "--without-cups",
            "--without-dbus",
            "--without-gphoto",
            "--without-gstreamer",
            "--without-kerberos",
            "--without-netapi",
            "--without-oss",
            "--without-pcap",
            "--without-sane",
            "--without-smartcard",
            "--without-usb",
            "--without-v4l2",
            "--without-wayland",
        ]))?;
    run(Command::new("make")
        .current_dir(&wine)
        .arg(format!("-j{jobs}")))?;
    let mut dest = std::ffi::OsString::from("DESTDIR=");
    dest.push(work.join("wine-root"));
    run(Command::new("make")
        .current_dir(&wine)
        .arg("install")
        .arg(dest))?;
    run(Command::new("cmake")
        .arg("-S")
        .arg(sources.join("box64-0.4.4"))
        .arg("-B")
        .arg(&box64)
        .args([
            "-DARM64=ON",
            "-DBAD_SIGNAL=ON",
            "-DNOGIT=ON",
            "-DCMAKE_SYSTEM_NAME=Linux",
            "-DCMAKE_SYSTEM_PROCESSOR=aarch64",
            "-DCMAKE_C_COMPILER=aarch64-linux-gnu-gcc",
            "-DCMAKE_BUILD_TYPE=Release",
        ]))?;
    run(Command::new("cmake")
        .arg("--build")
        .arg(box64)
        .args(["--parallel", jobs]))
}

fn main() -> io::Result<()> {
    let mut args = env::args_os().skip(1).map(PathBuf::from);
    let (Some(source), Some(work), Some(recipe), None) =
        (args.next(), args.next(), args.next(), args.next())
    else {
        return Err(io::Error::other(
            "Expected source, work and recipe directories",
        ));
    };
    let jobs = env::var("BUILD_JOBS")
        .ok()
        .filter(|s| !s.is_empty())
        .unwrap_or_else(|| "3".into());
    if jobs.parse::<std::num::NonZeroU32>().is_err() {
        return Err(io::Error::other("Invalid BUILD_JOBS"));
    }
    build(
        &source.canonicalize()?,
        &work,
        &recipe.canonicalize()?,
        &jobs,
    )
}

#[test]
fn archives_have_distinct_allow_lists() {
    let wine = "c07a6857933c1fc60dff5448d79f39c92481c1e9db5aa628db9d0358446e0701";
    assert!(allowed(WINE, wine));
    assert!(!allowed(BOX, wine));
    assert!(allowed(
        BOX,
        "99c6de4f509e46ab1de15df740d0e0ea338a7790efa3f67510dfbb975cc24029"
    ));
    assert!(allowed(
        BOX,
        "8bd2236676f3805486fc420d40e74fccc2256fbf9c36569c4b842c17b00c6ce9"
    ));
    assert!(!allowed(WINE, ""));
}
