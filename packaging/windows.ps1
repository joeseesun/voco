# [INPUT]: 校验 Blood、Sherpa ONNX 和 zlib。通过 Rust 构建 TinyASR。将更新公钥嵌入程序。
# [OUTPUT]: 仅在 Blood 测试期间添加原生库搜索路径。编译并装入本机 Agent DLL 和命令行。生成 Windows x64 安装包和摘要。用上版公开包验证升级。测试程序只进模型样本目录。
# [POS]: 在 Windows 主机上执行，与 Mac 打包流程隔离。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
Set-Location "$PSScriptRoot/.."
$build = Join-Path $PWD 'build/win'
New-Item $build -ItemType Directory -Force | Out-Null
function Get-VerifiedFile($url,$file,$sha) {
    if (!(Test-Path $file)) { curl.exe -fsSL --retry 3 -o $file $url }
    if ((Get-FileHash $file).Hash -ne $sha) { throw "Wrong SHA256 for $file" }
}
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64'
Get-VerifiedFile 'https://github.com/anomalyco/blood/releases/download/v0.0.30/blood-0.0.30-windows-x86_64.zip' "$build/blood.zip" 'cd2afe5aeeb4a63d72cf7800b27bb349a99b069ddbae7592852778dbf9fddbec'
tar -xf "$build/blood.zip" -C $build
$blood = (Get-ChildItem $build -Filter blood.exe -Recurse | Select-Object -First 1).FullName
& $blood --version
$lib = 'sherpa-onnx-v1.13.3-win-x64-shared-MD-Release-no-tts-lib'
Get-VerifiedFile "https://github.com/k2-fsa/sherpa-onnx/releases/download/v1.13.3/$lib.tar.bz2" "$build/sdk.tbz" '89dd130647641b3ff11c15f78e2d0f40a7fcbe67e65ec7c41c4a7a420e8e397d'
tar -xf "$build/sdk.tbz" -C $build
& $blood pkg fetch
& $blood load --stage-only .
& $blood check
Copy-Item "$build/$lib/lib/*.lib" $build -Force
Get-VerifiedFile "https://raw.githubusercontent.com/nlohmann/json/v3.12.0/single_include/nlohmann/json.hpp" "$build/json.hpp" "aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63"
Get-VerifiedFile 'https://github.com/madler/zlib/archive/refs/tags/v1.3.1.zip' "$build/zlib.zip" '50b24b47bf19e1f35d2a21ff36d2a366638cdf958219a66f30ce0861201760e6'
tar -xf "$build/zlib.zip" -C $build
$z = "$build/zlib-1.3.1"
Push-Location $z
try {
    cl.exe /nologo /c /O2 /MD adler32.c crc32.c inffast.c inflate.c inftrees.c zutil.c
} finally { Pop-Location }
Copy-Item "$z/zlib.h","$z/zconf.h" $build -Force
cargo rustc --manifest-path Native/tinyasr/Cargo.toml --target-dir "$build/rust" --target x86_64-pc-windows-msvc --locked --release --features std,c-api --lib --crate-type cdylib
cargo rustc --manifest-path Native/agent/Cargo.toml --target-dir "$build/rust" --target x86_64-pc-windows-msvc --locked --release --lib --crate-type cdylib
cargo build --manifest-path Native/agent/Cargo.toml --target-dir "$build/rust" --target x86_64-pc-windows-msvc --locked --release --bin voco-cli
$rust = "$build/rust/x86_64-pc-windows-msvc/release"
Copy-Item "$rust/voco_agent.dll.lib" "$build/voco_agent.lib" -Force
Copy-Item "$rust/voco_agent.dll" "$build/voco_agent.dll" -Force
Copy-Item "$rust/tinyasr.dll.lib" "$build/tinyasr.lib" -Force
Copy-Item "$rust/tinyasr.dll" "$build/tinyasr.dll" -Force
$vad = [IO.Compression.GzipStream]::new([IO.File]::OpenRead("$PWD/assets/tinyasr/silero_vad.onnx.gz"),[IO.Compression.CompressionMode]::Decompress)
$target = [IO.File]::Create("$build/silero_vad.onnx")
try { $vad.CopyTo($target) } finally { $target.Dispose(); $vad.Dispose() }
$pub = ((Get-Content packaging/windows-public.pem) | Where-Object { $_ -notmatch '^-----' }) -join ''
if ([Convert]::FromBase64String($pub).Length -ne 422) { throw 'Missing Windows update public key' }
[IO.File]::WriteAllText("$build/update-key.h", "static const char* updatePublicKey = ""$pub"";")
cl.exe /nologo /c /O2 /utf-8 /EHsc /std:c++17 /MD "/I$build" Native/windows/voco.cpp "/Fo$build/voco.obj"
lib.exe /nologo "/out:$build/voco-win.lib" "$build/voco.obj" "$z/adler32.obj" "$z/crc32.obj" "$z/inffast.obj" "$z/inflate.obj" "$z/inftrees.obj" "$z/zutil.obj"
Copy-Item "$build/$lib/lib/*.dll" $build -Force
& $blood build voco.main -o "$build/Voco.exe"
dumpbin /dependents "$build/Voco.exe"
# ==== Blood 的测试程序位于独立目录。只给测试进程补齐 DLL 搜索路径。 ====
$runtimePath = $env:PATH
try {
    $env:PATH = "$build;$runtimePath"
    & $blood test
} finally {
    $env:PATH = $runtimePath
}
& $blood lint
editbin /subsystem:windows "$build/Voco.exe"
$pack = "$build/staging"
New-Item $pack -ItemType Directory -Force | Out-Null
Copy-Item "$build/Voco.exe","$build/voco_agent.dll","$rust/voco-cli.exe","$build/sherpa-onnx-c-api.dll","$build/onnxruntime*.dll","assets/*.ico",LICENSE $pack -Force
$crt = Get-ChildItem "$env:VCToolsRedistDir/x64" -Directory -Filter 'Microsoft.VC*.CRT' | Select-Object -First 1
if (!$crt) { throw 'Missing x64 Visual C++ redistributable' }
Copy-Item "$($crt.FullName)/*.dll" $pack -Force
Copy-Item Native/Notices $pack -Recurse -Force
Copy-Item "$z/LICENSE" "$pack/Notices/zlib.txt" -Force
Copy-Item "$build/silero_vad.onnx","$build/tinyasr.dll" $pack -Force
New-Item "$pack/assets" -ItemType Directory -Force | Out-Null
Copy-Item assets/icons,assets/sounds "$pack/assets" -Recurse -Force
Copy-Item assets/*-256.png "$pack/assets" -Force
$archive = 'sherpa-onnx-sense-voice-zh-en-ja-ko-yue-int8-2024-07-17'
Get-VerifiedFile "https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models/$archive.tar.bz2" "$build/model.tbz" '7d1efa2138a65b0b488df37f8b89e3d91a60676e416f515b952358d83dfd347e'
tar -xf "$build/model.tbz" -C $build "$archive/model.int8.onnx" "$archive/tokens.txt" "$archive/test_wavs"
Copy-Item "$build/$archive/model.int8.onnx","$build/$archive/tokens.txt" $pack -Force
if ((Get-FileHash "$pack/model.int8.onnx").Hash -ne 'c71f0ce00bec95b07744e116345e33d8cbbe08cef896382cf907bf4b51a2cd51' -or
    (Get-FileHash "$pack/tokens.txt").Hash -ne 'f449eb28dc567533d7fa59be34e2abca8784f771850c78a47fb731a31429a1dc') { throw 'Wrong SenseVoice model' }
if ($env:GITHUB_ACTIONS) {
    Copy-Item "$build/$lib/lib/*.dll" "$build/$archive" -Force
    Copy-Item "$build/silero_vad.onnx","$build/tinyasr.dll" "$build/$archive" -Force
    cl.exe /nologo /utf-8 /O2 /EHsc /std:c++17 /MD "/I$build" tests/windows.cpp "/Fo$build/test.obj" "/Fe$build/$archive/check.exe" /link "/LIBPATH:$build" voco-win.lib tinyasr.lib sherpa-onnx-c-api.lib bcrypt.lib winmm.lib shell32.lib advapi32.lib winhttp.lib crypt32.lib comdlg32.lib windowscodecs.lib comctl32.lib sapi.lib uuid.lib ole32.lib oleaut32.lib user32.lib gdi32.lib dwmapi.lib uiautomationcore.lib
    $testKey = [Security.Cryptography.RSA]::Create(3072)
    try {
        $body = @{
            product='voco';platform='windows-x64';version='9.9.9'
            full=@{bytes=160000000;sha256=('a'*64)}
            patch=@{bytes=30000000;sha256=('b'*64);base='sensevoice-20240717'}
        } | ConvertTo-Json -Compress
        $raw = [Text.Encoding]::UTF8.GetBytes($body)
        $signature = $testKey.SignData($raw,[Security.Cryptography.HashAlgorithmName]::SHA256,[Security.Cryptography.RSASignaturePadding]::Pkcs1)
        $fixture = @{
            pub=[Convert]::ToBase64String($testKey.ExportSubjectPublicKeyInfo())
            payload=[Convert]::ToBase64String($raw)
            signature=[Convert]::ToBase64String($signature)
        } | ConvertTo-Json -Compress
        [IO.File]::WriteAllText("$build/$archive/test_wavs/updates.json",$fixture)
    } finally { $testKey.Dispose() }
    & "$build/$archive/check.exe" "$build/$archive/test_wavs"
    if (Test-Path "$pack/check.exe") { throw "Test executable in staging" }
}
$iscc = "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe"
if (!(Test-Path $iscc) -and $env:GITHUB_ACTIONS -and !(Get-Command iscc.exe -ErrorAction SilentlyContinue)) {
    choco install innosetup --version=6.4.3 --yes --no-progress
}
if (!(Test-Path $iscc)) { $iscc = (Get-Command iscc.exe).Source }
& $iscc /Qp packaging/windows.iss
& $iscc /Qp /DPatch packaging/windows.iss
$installer = Get-Item "$build/release/Voco-1.1.4-windows-x64.exe"
$patch = Get-Item "$build/release/Voco-1.1.4-windows-x64-patch.exe"
if ($patch.Length -gt $installer.Length * 0.9) { throw 'Insufficient patch savings' }
foreach ($file in @($installer,$patch)) {
    $sha = (Get-FileHash $file).Hash.ToLower()
    [IO.File]::WriteAllText("$file.sha256","$sha  $($file.Name)`n")
    Write-Host "$sha  $($file.Name)"
}
if ($env:GITHUB_ACTIONS) {
    Get-VerifiedFile 'https://github.com/joeseesun/voco/releases/download/v1.1.3/Voco-1.1.3-windows-x64.exe' "$build/base.exe" 'ca61e6e7ee2d18c67027664b56eaf49418c74f1f44a334901f29b853ab8f5001'
    & ./tests/install-windows.ps1 $installer.FullName $build $patch.FullName "$build/$archive/check.exe"
}
