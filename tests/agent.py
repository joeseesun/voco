# [INPUT]: 指定 CLI 可执行文件。可选 --sdk 使用 MCP Python SDK。
# [OUTPUT]: 验证默认写入、移除及显式只读。在临时目录启动 Blood 测试宿主，验证读写授权、真实词典和双向预览。
# [POS]: 不启动桌面或用户的 Agent。不修改真实主目录、词典和客户端配置。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
import asyncio
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

cli = str(Path(sys.argv[1]).resolve())
blood = shutil.which("blood") or str(Path.home() / ".local/blood/blood")


def run(*args, code=0, stdin=None):
    proc = subprocess.run([cli, *args], input=stdin, env=env, text=True, capture_output=True, timeout=10)
    assert proc.returncode == code, (args, proc.returncode, proc.stderr)
    if code:
        assert not proc.stdout and proc.stderr
        return proc.stderr
    assert not proc.stderr, proc.stderr
    return proc.stdout


def command(*args):
    return json.loads(run(*args, "--json"))


def protocol(read_only):
    meta = {"io.modelcontextprotocol/protocolVersion": "2026-07-28",
            "io.modelcontextprotocol/clientInfo": {"name": "tests", "version": "1"},
            "io.modelcontextprotocol/clientCapabilities": {}}
    with subprocess.Popen([cli, "mcp"] + (["--read-only"] if read_only else []), env=env, text=True, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE) as process:
        def send(method, params, ticket):
            msg = dict(jsonrpc="2.0", method=method, params=params)
            if ticket is not None:
                msg["id"] = ticket
            process.stdin.write(json.dumps(msg) + "\n")
            process.stdin.flush()
            if ticket is not None:
                answer = json.loads(process.stdout.readline())
                assert answer["id"] == ticket
                return answer

        assert "2026-07-28" in send("server/discover", {"_meta": meta}, 0)["result"]["supportedVersions"]
        status = send("tools/call", {"_meta": meta, "name": "voco_status"}, 1)["result"]["structuredContent"]
        assert status["writable"] and status["mcp_writable"] == (not read_only)
        meta["io.modelcontextprotocol/protocolVersion"] = "2099-01-01"
        assert send("ping", {"_meta": meta}, 2)["error"]["code"] == -32022
        assert send("initialize", {"protocolVersion": "2025-11-25", "capabilities": {},
                                   "clientInfo": {"name": "tests", "version": "1"}}, 3)["result"]["protocolVersion"] == "2025-11-25"
        send("notifications/initialized", {}, None)
        tools = send("tools/list", {}, 4)["result"]["tools"]
        assert len(tools) == (9 if read_only else 11)
        pair = {"wrong": "乔母", "right": "乔木"}
        result = send("tools/call", {"name": "voco_add", "arguments": pair}, 5)
        if read_only:
            assert all(t["annotations"]["readOnlyHint"] for t in tools) and "error" in result
        else:
            assert result["result"]["structuredContent"]["result"] == "added"
            reply = send("tools/call", {"name": "voco_remove", "arguments": pair}, 8)
            assert reply["result"]["structuredContent"]["result"] == "removed"
        assert "error" in send("tools/call", {"name": "voco_status", "arguments": {"op": "add"}}, 6)
        assert send("tools/call", {"name": "voco_history", "arguments": {"limit": 0}}, 7)["error"]["code"] == -32602
        assert send("ping", {}, "end")["result"] == {}
        process.stdin.close()
        assert process.wait(4) == 0


async def sdk():
    from mcp import ClientSession, StdioServerParameters
    from mcp.client.stdio import stdio_client

    cfg = command("mcp", "config", "--write")["mcpServers"]["voco"]
    async with stdio_client(StdioServerParameters(**cfg, env=env)) as (reader, writer):
        async with ClientSession(reader, writer) as client:
            await client.initialize()
            assert len((await client.list_tools()).tools) == 11
            pair = {"wrong": "乔母", "right": "乔木"}
            result = await client.call_tool("voco_add", pair)
            assert not result.isError and result.structuredContent["result"] == "added"
            assert command("apply", "你好乔母")["text"] == "你好乔木"
            assert (await client.call_tool("voco_remove", dict(pair, right="乔目"))).isError
            assert (await client.call_tool("voco_remove", pair)).structuredContent["result"] == "removed"
            assert command("apply", "你好乔母")["text"] == "你好乔母"


def exercise():
    assert command("status")["history_count"] == 3
    assert len(command("history", "--limit", "1")["items"]) == 1
    hit = command("search", "voko")["items"][0]
    assert run("read", hit["id"], "--raw").strip() == hit["raw"]
    assert command("read", hit["id"])["text"] == hit["text"]
    assert command("review")["items"] == [dict(wrong="Voko", right="Voco", count=2)]
    assert command("suggest", "这个是乔母的项目", "这个是乔木的项目")["items"][0]["wrong"] == "乔母"
    assert not command("suggest", "先别发布", "先发布")["items"]
    assert command("check", "Voko", "Voco")["result"] == "valid"
    assert not command("pairs")["items"]
    assert command("mcp", "config") == command("mcp", "config", "--write")
    assert command("mcp", "config", "--read-only")["mcpServers"]["voco"]["args"] == ["mcp", "--read-only"]
    protocol(True)
    protocol(False)
    assert not command("pairs")["items"]
    with ThreadPoolExecutor(max_workers=4) as pool:
        results = list(pool.map(lambda _: command("add", "Voko", "Voco")["result"], range(8)))
    assert results.count("added") == 1 and results.count("unchanged") == 7
    assert command("pairs", "voko")["items"] == [dict(wrong="Voko", right="Voco", manual=True)]
    assert not command("review")["items"]
    assert run("apply", "-", stdin="你好 Voko 和 VokoID").strip() == "你好 Voco 和 VokoID"
    assert command("history")["items"][0]["text"] == "普通输入"
    assert "error" in json.loads(run("add", "Voko", "Voko2", "--json", code=1))
    run("remove", "Voko", "错误", code=1)
    run("add", "Voco", "连环", code=1)
    run("add", "X"*49, "Y", code=2)
    run("history", "--limit", "51", code=2)
    assert command("remove", "Voko", "Voco")["result"] == "removed"
    assert command("apply", "你好 Voko")["text"] == "你好 Voko"
    if "--sdk" in sys.argv:
        asyncio.run(sdk())
    assert not (support / "Recovery/recent.json").exists()
    dictionary = support / "dictionary.json"
    assert dictionary.stat().st_mode & 0o777 == 0o600 and json.loads(dictionary.read_text()) == {"entries": []}
    assert (support / "Agent").stat().st_mode & 0o777 == 0o700


with tempfile.TemporaryDirectory(dir="/tmp", prefix="voco-agent-") as tmp:
    support = Path(tmp) / "Library/Application Support/Voco"
    env = dict(os.environ, HOME=tmp, CFFIXED_USER_HOME=tmp, VOCO_AGENT_TEST_HOME=tmp,
               XDG_CACHE_HOME=os.environ.get("XDG_CACHE_HOME", str(Path.home()/".cache")), BLOOD_NO_VERDICT_CACHE="1")
    env.pop("LOCALAPPDATA", None)
    env.setdefault("BLOOD_PKG_CACHE", str(Path(env["XDG_CACHE_HOME"])/"blood/v1/pkgs"))
    run("status", code=1)
    run("install")
    run("install")
    assert (Path(tmp)/".local/bin/voco").resolve() == Path(cli)
    host = subprocess.Popen([blood, "test", "--offline", "-k", "Agent 进程联调",
                             "--engine", "native", "--timeout", "70"], env=env)
    try:
        for _ in range(1200):
            if (support / "Agent/v1.sock").is_socket():
                break
            assert host.poll() is None
            time.sleep(0.05)
        else:
            raise TimeoutError("等待测试宿主启动超时")
        exercise()
    finally:
        (Path(tmp)/"stop").touch()
        assert host.wait(40) == 0
    run("status", code=1)
    print("OK: CLI, stdio MCP, permissions, review, concurrent add, native preview, undo" +
          (", Python MCP SDK" if "--sdk" in sys.argv else ""))
