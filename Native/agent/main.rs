// [INPUT]: 接收终端参数、管道文本和 MCP 启动参数。
// [OUTPUT]: MCP 默认读写，支持显式只读。帮助指向模型与连接。命令行与 MCP 共享工具。标准输出只写结果，诊断走标准错误。
// [POS]: 随 Voco 打包的独立入口。不启动界面或后台录音。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
mod mcp;
mod tools;
mod wire;
use serde_json::{Value, json};
use std::{
    env,
    io::{self, Read},
    process::ExitCode,
};
use tools::TOOLS;

fn version() -> &'static str {
    include_str!("../../package.blood")
        .lines()
        .find_map(|line| line.trim().strip_prefix("version: "))
        .map(|v| v.trim_matches('"'))
        .unwrap_or(env!("CARGO_PKG_VERSION"))
}
fn help() {
    println!(
        "Voco {} · 在「模型与连接 → CLI 与 MCP」调整本机访问。使用 --json 输出 JSON。",
        version()
    );
    for t in TOOLS {
        let mut usage = t.name.to_owned();
        for k in t.required {
            usage += &format!(" <{k}>")
        }
        for k in t.optional {
            usage += if *k == "limit" {
                " [--limit 1..50]"
            } else if *k == "query" {
                " [query]"
            } else {
                " [id] [--raw]"
            }
        }
        println!("  {usage:32} {}", t.help)
    }
    println!(
        "  apply -                          从标准输入预览纠错\n  mcp [--read-only|--write]        启动 stdio 服务，默认读写，受应用授权限制\n  mcp config [--read-only|--write]             输出连接配置，不修改客户端"
    );
    #[cfg(unix)]
    println!("  install                          创建 ~/.local/bin/voco 软链接，不覆盖已有文件");
}

fn show(value: &Value, raw: bool) {
    if let Some(items) = value["items"].as_array() {
        if items.is_empty() {
            println!("没有匹配项。")
        }
        for item in items {
            if let Some(id) = item["id"].as_str() {
                println!("{}  {}", id, item["text"].as_str().unwrap_or(""));
                if let Some(text) = item["raw"].as_str() {
                    println!("  原稿  {text}")
                }
            } else {
                let source = if let Some(n) = item["count"].as_u64() {
                    format!("候选，出现 {n} 次")
                } else if item["manual"] == true {
                    "手动".into()
                } else {
                    "自动".into()
                };
                println!(
                    "{} → {}  ({source})",
                    item["wrong"].as_str().unwrap_or(""),
                    item["right"].as_str().unwrap_or("")
                );
            }
        }
    } else if let Some(text) = value[if raw { "raw" } else { "text" }].as_str() {
        println!("{text}")
    } else {
        println!("{}", serde_json::to_string_pretty(value).unwrap())
    }
}

fn run(mut args: Vec<String>, json_mode: bool) -> Result<(), (u8, String)> {
    let usage = |m: &str| (2, format!("{m} 请运行 voco --help。"));
    let local = |m: &str| (1, m.to_owned());
    if args.is_empty() || matches!(args[0].as_str(), "--help" | "-h" | "help") {
        help();
        return Ok(());
    }
    let cmd = args.remove(0);
    if cmd == "--version" || cmd == "-V" {
        if json_mode {
            println!("{}", json!({"version":version()}))
        } else {
            println!("voco {}", version())
        }
        return Ok(());
    }
    if cmd == "mcp" {
        let write = match args.last().map(String::as_str) {
            Some("--read-only" | "--write") => args.pop().unwrap() == "--write",
            _ => true,
        };
        if args == ["config"] {
            let exe = env::current_exe().map_err(|_| local("无法定位命令行。"))?;
            let params = ["mcp", if write { "--write" } else { "--read-only" }];
            println!(
                "{}",
                json!({"mcpServers":{"voco":{"command":exe,"args":params}}})
            );
            return Ok(());
        }
        if !args.is_empty() {
            return Err(usage("MCP 参数错误。"));
        }
        return mcp::serve(write).map_err(|_| local("MCP 管道已关闭。"));
    }
    #[cfg(unix)]
    if cmd == "install" && args.is_empty() {
        let dir =
            std::path::PathBuf::from(env::var_os("HOME").ok_or_else(|| local("找不到用户目录。"))?)
                .join(".local/bin");
        let path = dir.join("voco");
        let exe = env::current_exe().map_err(|_| local("无法定位命令行。"))?;
        std::fs::create_dir_all(dir).map_err(|_| local("无法创建 ~/.local/bin。"))?;
        if std::fs::read_link(&path).ok().as_ref() != Some(&exe) {
            std::os::unix::fs::symlink(exe, &path)
                .map_err(|_| local("无法建立软链接。请检查同名文件与权限。"))?;
        }
        println!("{}", json!({"path":path}));
        return Ok(());
    }
    let t = TOOLS
        .iter()
        .find(|t| t.name == cmd)
        .ok_or_else(|| usage("未知命令。"))?;
    let mut params = json!({});
    let mut raw = false;
    let mut pos = t
        .required
        .iter()
        .chain(t.optional)
        .filter(|k| **k != "limit");
    let mut iter = args.into_iter();
    let mut flags = true;
    while let Some(arg) = iter.next() {
        if flags && arg == "--" {
            flags = false;
            continue;
        }
        if flags && arg == "--limit" && params["limit"].is_null() {
            params["limit"] = json!(
                iter.next()
                    .and_then(|x| x.parse::<u64>().ok())
                    .ok_or_else(|| usage("数量无效。"))?
            );
        } else if flags && arg == "--raw" && cmd == "read" {
            raw = true
        } else {
            if flags && arg.starts_with("--") {
                return Err(usage("未知选项。"));
            }
            let key = pos.next().ok_or_else(|| usage("参数过多。"))?;
            if cmd == "apply" && arg == "-" && flags {
                let mut text = String::new();
                io::stdin()
                    .take((wire::REQUEST + 1) as u64)
                    .read_to_string(&mut text)
                    .map_err(|_| usage("请提供 UTF-8 文本。"))?;
                params[*key] = json!(text);
            } else {
                params[*key] = json!(arg)
            }
        }
    }
    if !t.validate(&params) {
        return Err(usage("参数缺失或超出范围。"));
    }
    let result = tools::call(t, params).map_err(|e| (1, e))?;
    if json_mode {
        println!("{result}")
    } else {
        show(&result, raw)
    }
    Ok(())
}

fn main() -> ExitCode {
    let mut args: Vec<_> = env::args().skip(1).collect();
    let mut json_mode = false;
    if let Some(i) = args
        .iter()
        .take_while(|x| x.as_str() != "--")
        .position(|x| x == "--json")
    {
        args.remove(i);
        json_mode = true
    }
    match run(args, json_mode) {
        Ok(()) => ExitCode::SUCCESS,
        Err((code, msg)) => {
            if json_mode {
                eprintln!("{}", json!({"error":msg,"code":code}))
            } else {
                eprintln!("{msg}")
            }
            ExitCode::from(code)
        }
    }
}
