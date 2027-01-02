// [INPUT]: 读取用户数据目录。两端用同一格式传输 UTF-8。
// [OUTPUT]: Linux 套接字使用 XDG 配置目录。解析本机套接字路径。限制每帧字节数。
// [POS]: 应用和命令行共用。每条连接只交换一对消息。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#[cfg(unix)]
pub use std::os::unix::net::UnixStream;
use std::{
    env,
    io::{self, Read, Write},
    path::PathBuf,
};
#[cfg(windows)]
pub use uds_windows::UnixStream;

pub const REQUEST: usize = 16384;
pub const RESPONSE: usize = 16 * 1024 * 1024;
pub fn endpoint() -> io::Result<PathBuf> {
    let root = if cfg!(windows) {
        "LOCALAPPDATA"
    } else {
        "HOME"
    };
    let mut base = PathBuf::from(env::var_os(root).ok_or(io::ErrorKind::NotFound)?);
    if !base.is_absolute() {
        return Err(io::ErrorKind::InvalidInput.into());
    }
    if cfg!(target_os = "linux") {
        base = env::var_os("XDG_CONFIG_HOME")
            .map(PathBuf::from)
            .filter(|p| p.is_absolute())
            .unwrap_or_else(|| base.join(".config"));
    } else if !cfg!(windows) {
        base.push("Library/Application Support");
    }
    Ok(base.join("Voco/Agent/v1.sock"))
}

pub fn send(s: &mut UnixStream, data: &[u8]) -> io::Result<()> {
    s.write_all(&(data.len() as u32).to_be_bytes())?;
    s.write_all(data)
}
pub fn receive(s: &mut UnixStream, max: usize) -> io::Result<Vec<u8>> {
    let mut n = [0; 4];
    s.read_exact(&mut n)?;
    let size = u32::from_be_bytes(n) as usize;
    if size == 0 || size > max {
        return Err(io::ErrorKind::InvalidData.into());
    }
    let mut data = vec![0; size];
    s.read_exact(&mut data)?;
    Ok(data)
}
