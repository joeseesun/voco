# [INPUT]: 临时 Git 仓库、合成的本机包与来源记录。
# [OUTPUT]: 核对归档漏项、等效补丁、脏工作树和旧包错配。
# [POS]: test.sh 在隔离目录验证合并检查，不接触用户应用或远端。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
import os
from pathlib import Path
import plistlib
import runpy
import subprocess
import sys
import tempfile

check = Path(__file__).resolve().parents[1] / "packaging/check_integration.py"
installed_revision = runpy.run_path(str(check))["installed_revision"]


def git(*args):
    return subprocess.check_output(["git", *args], text=True).strip()


def audit(expected):
    result = subprocess.run([sys.executable, check, "--require-all"], capture_output=True, text=True)
    assert result.returncode == expected, result.stdout + result.stderr
    return result.stdout


def verify():
    git("init", "-q", "-b", "main")
    git("config", "user.name", "Test")
    git("config", "user.email", "test@example.invalid")
    git("commit", "-qm", "base", "--allow-empty")
    git("switch", "-q", "--detach")
    Path("feature").write_text("one")
    git("add", "feature")
    git("commit", "-qm", "feature")
    git("tag", "archive/task")
    git("switch", "-q", "main")
    assert "待核对" in audit(1)
    git("commit", "-qm", "other", "--allow-empty")
    git("cherry-pick", "archive/task")
    assert "补丁等效" in audit(0)
    Path("untracked").touch()
    assert "未提交" in audit(1)

    app = Path("Voco.app")
    binary = Path("Contents/MacOS/Voco")
    legacy = Path("build")
    for folder in (app, legacy / app):
        (folder / binary).parent.mkdir(parents=True)
        (folder / binary).write_bytes(b"test")
    info = app / "Contents/Info.plist"
    info.write_bytes(plistlib.dumps({}))
    head = git("rev-parse", "HEAD")
    (legacy / "commit.txt").write_text(head)
    assert installed_revision(app, legacy) == head
    (app / binary).write_bytes(b"next")
    try:
        installed_revision(app, legacy)
    except ValueError:
        pass
    else:
        raise AssertionError("旧包来源错配未拦截")
    info.write_bytes(plistlib.dumps({"VocoSourceCommit": head}))
    assert installed_revision(app, None) == head


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        for name in list(os.environ):
            if name.startswith("GIT_"):
                del os.environ[name]
        os.environ.update(GIT_CONFIG_GLOBAL=os.devnull, GIT_CONFIG_NOSYSTEM="1")
        os.chdir(tmp)
        verify()
    print("OK: archive coverage, equivalent patch, worktree, installed revision")
