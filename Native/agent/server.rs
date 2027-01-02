// [INPUT]: Windows 用独占句柄。Mac 用文件锁。用户授权后监听用户目录内的本机套接字。接收有长度上限的请求。
// [OUTPUT]: Blood 领取请求并回传结果。取消授权或等待超时后丢弃未领取的请求。
// [POS]: 单个后台线程串行等待。不从后台读写应用状态或词典。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
mod wire;
#[cfg(unix)]
use std::os::unix::{
    fs::{FileTypeExt, PermissionsExt},
    net::UnixListener,
};
use std::{
    ffi::{CStr, c_char},
    fs, io,
    sync::{
        Mutex,
        atomic::{AtomicBool, Ordering},
        mpsc,
    },
    time::Duration,
};
#[cfg(windows)]
use uds_windows::UnixListener;
use wire::UnixStream;

struct Request {
    data: Vec<u8>,
    reply: mpsc::Sender<Vec<u8>>,
}
static PENDING: Mutex<Option<Request>> = Mutex::new(None);
static ACTIVE: Mutex<Option<mpsc::Sender<Vec<u8>>>> = Mutex::new(None);
static ENABLED: AtomicBool = AtomicBool::new(false);
static STARTED: Mutex<bool> = Mutex::new(false);
static READY: AtomicBool = AtomicBool::new(false);

fn serve(mut stream: UnixStream) -> io::Result<()> {
    stream.set_read_timeout(Some(Duration::from_secs(2)))?;
    stream.set_write_timeout(Some(Duration::from_secs(2)))?;
    let data = wire::receive(&mut stream, wire::REQUEST)?;
    if data.contains(&0) || std::str::from_utf8(&data).is_err() {
        return Ok(());
    }
    let (reply, rx) = mpsc::channel();
    {
        let mut slot = PENDING.lock().unwrap();
        if !ENABLED.load(Ordering::Acquire) {
            return Ok(());
        }
        *slot = Some(Request { data, reply });
        READY.store(true, Ordering::Release);
    }
    let result = rx.recv_timeout(Duration::from_secs(4));
    clear();
    if let Ok(bytes) = result {
        wire::send(&mut stream, &bytes)?
    }
    Ok(())
}

fn clear() {
    let mut slot = PENDING.lock().unwrap();
    READY.store(false, Ordering::Release);
    *slot = None;
}

fn start() -> io::Result<()> {
    let path = wire::endpoint()?;
    let dir = path.parent().unwrap();
    fs::create_dir_all(dir)?;
    if !fs::symlink_metadata(dir)?.is_dir() {
        return Err(io::ErrorKind::PermissionDenied.into());
    }
    #[cfg(unix)]
    fs::set_permissions(dir, fs::Permissions::from_mode(0o700))?;
    let mut options = fs::File::options();
    #[cfg(windows)]
    {
        use std::os::windows::fs::OpenOptionsExt;
        options.share_mode(0);
    }
    let lock = options
        .read(true)
        .write(true)
        .create(true)
        .truncate(false)
        .open(dir.join("owner.lock"))?;
    #[cfg(unix)]
    lock.try_lock()?;
    if let Ok(meta) = fs::symlink_metadata(&path) {
        #[cfg(unix)]
        if !meta.file_type().is_socket() {
            return Err(io::ErrorKind::AlreadyExists.into());
        }
        #[cfg(windows)]
        {
            use std::os::windows::fs::MetadataExt;
            if meta.file_attributes() & 0x400 == 0 {
                return Err(io::ErrorKind::AlreadyExists.into());
            }
        }
        fs::remove_file(&path)?;
    }
    let listener = UnixListener::bind(&path)?;
    std::thread::Builder::new()
        .name("Voco Agent".into())
        .spawn(move || {
            let _guard = lock;
            loop {
                match listener.accept() {
                    Ok((stream, _)) => {
                        if ENABLED.load(Ordering::Acquire) {
                            let _ = serve(stream);
                        }
                    }
                    Err(_) => std::thread::sleep(Duration::from_millis(100)),
                }
            }
        })?;
    Ok(())
}

// 关闭时拒绝连接，清空待办。保留阻塞中的监听线程，避免重复绑定。
#[unsafe(no_mangle)]
pub extern "C" fn voco_agent_enable(on: i32) -> i32 {
    if on == 0 {
        ENABLED.store(false, Ordering::Release);
        clear();
        return 1;
    }
    let mut started = STARTED.lock().unwrap();
    if !*started {
        if start().is_err() {
            return 0;
        }
        *started = true;
    }
    ENABLED.store(true, Ordering::Release);
    1
}
#[unsafe(no_mangle)]
pub extern "C" fn voco_agent_pending() -> i32 {
    READY.load(Ordering::Acquire) as i32
}

/// # Safety
/// Blood 提供 cap 字节的独占缓冲。仅在主线程领取。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn voco_agent_take(out: *mut u8, cap: i32) -> i32 {
    let mut slot = PENDING.lock().unwrap();
    READY.store(false, Ordering::Release);
    let Some(req) = slot.take() else { return 0 };
    let n = req.data.len();
    if out.is_null() || cap < n as i32 {
        return 0;
    }
    unsafe { std::ptr::copy_nonoverlapping(req.data.as_ptr(), out, n) };
    *ACTIVE.lock().unwrap() = Some(req.reply);
    n as i32
}
/// # Safety
/// 主线程在下一次领取前传入以零结尾的 JSON。
#[unsafe(no_mangle)]
pub unsafe extern "C" fn voco_agent_reply(json: *const c_char) {
    if let Some(tx) = ACTIVE.lock().unwrap().take() {
        let bytes = unsafe { CStr::from_ptr(json) }.to_bytes();
        let _ = tx.send(if bytes.len() > wire::RESPONSE {
            br#"{"error":"Response too large"}"#.to_vec()
        } else {
            bytes.to_vec()
        });
    }
}
