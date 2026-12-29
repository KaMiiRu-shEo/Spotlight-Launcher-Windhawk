<#
.SYNOPSIS
  从 spotlight-launcher.wh.cpp 抽取集中式语言入口（L10N CORE）并编译运行离线测试（Windows PowerShell 5.1）。

.DESCRIPTION
  步骤：
  1. 在 spotlight-launcher.wh.cpp 中找到 // >>> L10N CORE BEGIN 与 // <<< L10N CORE END 标记；
  2. 把两标记之间的真实生产代码写到 build/l10n_core_extracted.inc（UTF-8 无 BOM）；
  3. 用 tools/winlibs 下的 g++.exe 以 C++17 编译 tests/l10n_tests.cpp；
  4. 临时把编译器目录加入本进程 PATH、把 TMP/TEMP 指向 build/tmp 后运行测试程序。
  构建产物只写入 build/（已被 .gitignore 忽略，不提交）。

  测试覆盖：
  - 语言选择规则：zh-CN 为中文；en、en-US、zh-TW、zh、zh-cn、空值、缺失值、读取失败一律英文回退；
  - 语言缓存与统一取词接口；
  - 文案表每条的键唯一、键格式、英文非空、中文非空且含中文、英文不含中文、格式占位符一致、保护记号不丢失；
  - 全部英文词条与改动前英文原文逐字一致（含 07D 新增的操作/详情面板与 F1 帮助页词条）；
  - 操作/详情面板与 F1 帮助页代表词条的中文译文核对；%s 替换不解释用户输入里的百分号。

  运行方法（项目根目录，Windows PowerShell 5.1）：
    powershell -NoProfile -ExecutionPolicy Bypass -File tests\run_l10n_tests.ps1
#>

$ErrorActionPreference = 'Stop'

$testsRoot = $PSScriptRoot
$projectRoot = Split-Path -Parent $testsRoot
$sourcePath = Join-Path $projectRoot 'spotlight-launcher.wh.cpp'
$testSource = Join-Path $testsRoot 'l10n_tests.cpp'
$buildDir = Join-Path $projectRoot 'build'
$tmpDir = Join-Path $buildDir 'tmp'
$extractedPath = Join-Path $buildDir 'l10n_core_extracted.inc'
$exePath = Join-Path $buildDir 'l10n_tests.exe'
$utf8NoBom = New-Object System.Text.UTF8Encoding($false)

if (-not (Test-Path -LiteralPath $sourcePath)) {
    Write-Output ("ERROR: source not found: " + $sourcePath)
    exit 2
}
if (-not (Test-Path -LiteralPath $testSource)) {
    Write-Output ("ERROR: test source not found: " + $testSource)
    exit 2
}

# 查找 WinLibs g++.exe（优先固定路径，其次在 tools\winlibs 下搜索）。
$gpp = Join-Path $projectRoot 'tools\winlibs\mingw64\bin\g++.exe'
if (-not (Test-Path -LiteralPath $gpp)) {
    $found = Get-ChildItem -LiteralPath (Join-Path $projectRoot 'tools\winlibs') -Recurse -Filter 'g++.exe' -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($found) {
        $gpp = $found.FullName
    } else {
        Write-Output ("ERROR: g++.exe not found under tools\winlibs; place WinLibs portable GCC first")
        exit 2
    }
}

# 1) 抽取 L10N CORE 标记之间的真实生产代码。
$sourceText = [System.IO.File]::ReadAllText($sourcePath, [System.Text.Encoding]::UTF8)
if ($sourceText.Length -gt 0 -and [int][char]$sourceText[0] -eq 0xFEFF) {
    $sourceText = $sourceText.Substring(1)
}
$beginMarker = '// >>> L10N CORE BEGIN'
$endMarker = '// <<< L10N CORE END'
$beginIdx = $sourceText.IndexOf($beginMarker, [System.StringComparison]::Ordinal)
if ($beginIdx -lt 0) {
    Write-Output "ERROR: L10N CORE BEGIN marker not found"
    exit 2
}
if ($sourceText.IndexOf($beginMarker, $beginIdx + 1, [System.StringComparison]::Ordinal) -ge 0) {
    Write-Output "ERROR: L10N CORE BEGIN marker appears more than once"
    exit 2
}
$contentStart = $sourceText.IndexOf("`n", $beginIdx)
if ($contentStart -lt 0) {
    Write-Output "ERROR: malformed L10N CORE BEGIN line"
    exit 2
}
$contentStart++
$endIdx = $sourceText.IndexOf($endMarker, $contentStart, [System.StringComparison]::Ordinal)
if ($endIdx -lt 0) {
    Write-Output "ERROR: L10N CORE END marker not found"
    exit 2
}
if ($sourceText.IndexOf($endMarker, $endIdx + 1, [System.StringComparison]::Ordinal) -ge 0) {
    Write-Output "ERROR: L10N CORE END marker appears more than once"
    exit 2
}
$coreText = $sourceText.Substring($contentStart, $endIdx - $contentStart)

New-Item -ItemType Directory -Force -Path $buildDir | Out-Null
New-Item -ItemType Directory -Force -Path $tmpDir | Out-Null
[System.IO.File]::WriteAllText($extractedPath, $coreText, $utf8NoBom)

$coreLines = ($coreText -split "`n").Count
Write-Output ("EXTRACTED l10n_bytes=" + $utf8NoBom.GetByteCount($coreText) + " l10n_lines=" + $coreLines + " path=build/l10n_core_extracted.inc")

# 2) 准备本进程环境并编译。
$oldTmp = $env:TMP
$oldTemp = $env:TEMP
$oldPath = $env:Path
$env:TMP = $tmpDir
$env:TEMP = $tmpDir
$env:Path = (Split-Path -Parent $gpp) + ';' + $env:Path

try {
    Write-Output ("COMPILER=" + $gpp)
    & $gpp --version | Select-Object -First 1

    & $gpp -std=c++17 -m64 -O2 -finput-charset=UTF-8 -fexec-charset=UTF-8 -I $buildDir $testSource -o $exePath 2>&1 | ForEach-Object { Write-Output $_ }
    $compileExit = $LASTEXITCODE
    Write-Output ("COMPILE_EXIT=" + $compileExit)
    if ($compileExit -ne 0) {
        exit $compileExit
    }

    # 3) 运行本地语言入口离线测试。
    & $exePath
    $runExit = $LASTEXITCODE
    Write-Output ("RUN_EXIT=" + $runExit)
    exit $runExit
} finally {
    $env:TMP = $oldTmp
    $env:TEMP = $oldTemp
    $env:Path = $oldPath
}
