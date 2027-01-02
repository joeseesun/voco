# [INPUT]: 从固定版本的发行包读取 Blood 和 Sherpa ONNX。
# [OUTPUT]: 生成 Windows x64 程序。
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
cl.exe /nologo /c /O2 /utf-8 /EHsc /std:c++17 /MD "/I$build" Native/windows/voco.cpp "/Fo$build/voco.obj"
lib.exe /nologo "/out:$build/voco-win.lib" "$build/voco.obj"
Copy-Item "$build/$lib/lib/*.dll" $build -Force
& $blood build voco.main -o "$build/Voco.exe"
dumpbin /dependents "$build/Voco.exe"
& $blood test
