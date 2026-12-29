<#
.SYNOPSIS
  从 spotlight-launcher.wh.cpp 抽取拼音核心并编译运行独立测试（Windows PowerShell 5.1）。

.DESCRIPTION
  步骤：
  1. 在 spotlight-launcher.wh.cpp 中找到 // >>> PINYIN CORE BEGIN 与 // <<< PINYIN CORE END 标记；
  2. 把两标记之间的内容写到 build/pinyin_core_extracted.inc（UTF-8 无 BOM）；
     同时抽取任务 05 的 // >>> APP SEARCH MERGE BEGIN 与 // <<< APP SEARCH MERGE END 之间内容，
     写到 build/app_search_merge_extracted.inc（与应用搜索合并纯逻辑共用同一份真实源码）；
     再抽取任务 08 基准用的原应用直接匹配 // >>> APP DIRECT MATCH BEGIN 与 // <<< APP DIRECT MATCH END
     之间内容，写到 build/app_direct_match_extracted.inc（与生产默认应用搜索共用同一份 Wox 匹配代码）；
  3. 用 tools/winlibs 下的 g++.exe 以 C++17 编译 tests/pinyin_core_tests.cpp；
  4. 临时把编译器目录加入本进程 PATH、把 TMP/TEMP 指向 build/tmp 后运行测试程序。
  构建产物只写入 build/（已被 .gitignore 忽略，不提交）。

  运行方法（项目根目录，Windows PowerShell 5.1）：
    powershell -NoProfile -ExecutionPolicy Bypass -File tests\run_core_tests.ps1
  可选：传入正式夹具路径（UTF-8 无 BOM、制表符分隔）：
    powershell -NoProfile -ExecutionPolicy Bypass -File tests\run_core_tests.ps1 -FixturesPath tests\fixtures\pinyin_cases.tsv
  可选：运行任务 05 应用搜索合并逻辑用例（与 -FixturesPath 二选一）：
    powershell -NoProfile -ExecutionPolicy Bypass -File tests\run_core_tests.ps1 -AppSearchPath tests\app_search_logic_cases.tsv
  可选：任务 08 性能基准（与上面两种用例模式互斥），并写出原始逐查询数据 TSV：
    powershell -NoProfile -ExecutionPolicy Bypass -File tests\run_core_tests.ps1 -Benchmark
    powershell -NoProfile -ExecutionPolicy Bypass -File tests\run_core_tests.ps1 -Benchmark -BenchmarkOut docs\验收材料\性能基准原始数据.tsv
#>
param(
    [string]$FixturesPath = '',
    [string]$AppSearchPath = '',
    [switch]$Benchmark,
    [string]$BenchmarkOut = ''
)

$ErrorActionPreference = 'Stop'

$testsRoot = $PSScriptRoot
$projectRoot = Split-Path -Parent $testsRoot
$sourcePath = Join-Path $projectRoot 'spotlight-launcher.wh.cpp'
$testSource = Join-Path $testsRoot 'pinyin_core_tests.cpp'
$buildDir = Join-Path $projectRoot 'build'
$tmpDir = Join-Path $buildDir 'tmp'
$extractedPath = Join-Path $buildDir 'pinyin_core_extracted.inc'
$exePath = Join-Path $buildDir 'pinyin_core_tests.exe'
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

# 1) 抽取标记之间的核心代码。
$sourceText = [System.IO.File]::ReadAllText($sourcePath, [System.Text.Encoding]::UTF8)
$beginMarker = '// >>> PINYIN CORE BEGIN'
$endMarker = '// <<< PINYIN CORE END'
$beginIdx = $sourceText.IndexOf($beginMarker, [System.StringComparison]::Ordinal)
if ($beginIdx -lt 0) {
    Write-Output "ERROR: PINYIN CORE BEGIN marker not found"
    exit 2
}
if ($sourceText.IndexOf($beginMarker, $beginIdx + 1, [System.StringComparison]::Ordinal) -ge 0) {
    Write-Output "ERROR: PINYIN CORE BEGIN marker appears more than once"
    exit 2
}
$contentStart = $sourceText.IndexOf("`n", $beginIdx)
if ($contentStart -lt 0) {
    Write-Output "ERROR: malformed PINYIN CORE BEGIN line"
    exit 2
}
$contentStart++
$endIdx = $sourceText.IndexOf($endMarker, $contentStart, [System.StringComparison]::Ordinal)
if ($endIdx -lt 0) {
    Write-Output "ERROR: PINYIN CORE END marker not found"
    exit 2
}
if ($sourceText.IndexOf($endMarker, $endIdx + 1, [System.StringComparison]::Ordinal) -ge 0) {
    Write-Output "ERROR: PINYIN CORE END marker appears more than once"
    exit 2
}
$coreText = $sourceText.Substring($contentStart, $endIdx - $contentStart)

New-Item -ItemType Directory -Force -Path $buildDir | Out-Null
New-Item -ItemType Directory -Force -Path $tmpDir | Out-Null
[System.IO.File]::WriteAllText($extractedPath, $coreText, $utf8NoBom)

$coreLines = ($coreText -split "`n").Count
Write-Output ("EXTRACTED core_bytes=" + $utf8NoBom.GetByteCount($coreText) + " core_lines=" + $coreLines + " path=build/pinyin_core_extracted.inc")

# 1b) 抽取应用搜索合并纯逻辑（APP SEARCH MERGE 标记之间），供应用搜索逻辑测试使用。
$mergeBeginMarker = '// >>> APP SEARCH MERGE BEGIN'
$mergeEndMarker = '// <<< APP SEARCH MERGE END'
$mergeBeginIdx = $sourceText.IndexOf($mergeBeginMarker, [System.StringComparison]::Ordinal)
if ($mergeBeginIdx -lt 0) {
    Write-Output "ERROR: APP SEARCH MERGE BEGIN marker not found"
    exit 2
}
if ($sourceText.IndexOf($mergeBeginMarker, $mergeBeginIdx + 1, [System.StringComparison]::Ordinal) -ge 0) {
    Write-Output "ERROR: APP SEARCH MERGE BEGIN marker appears more than once"
    exit 2
}
$mergeContentStart = $sourceText.IndexOf("`n", $mergeBeginIdx)
if ($mergeContentStart -lt 0) {
    Write-Output "ERROR: malformed APP SEARCH MERGE BEGIN line"
    exit 2
}
$mergeContentStart++
$mergeEndIdx = $sourceText.IndexOf($mergeEndMarker, $mergeContentStart, [System.StringComparison]::Ordinal)
if ($mergeEndIdx -lt 0) {
    Write-Output "ERROR: APP SEARCH MERGE END marker not found"
    exit 2
}
if ($sourceText.IndexOf($mergeEndMarker, $mergeEndIdx + 1, [System.StringComparison]::Ordinal) -ge 0) {
    Write-Output "ERROR: APP SEARCH MERGE END marker appears more than once"
    exit 2
}
$mergeText = $sourceText.Substring($mergeContentStart, $mergeEndIdx - $mergeContentStart)
$mergeExtractedPath = Join-Path $buildDir 'app_search_merge_extracted.inc'
[System.IO.File]::WriteAllText($mergeExtractedPath, $mergeText, $utf8NoBom)
$mergeLines = ($mergeText -split "`n").Count
Write-Output ("EXTRACTED merge_bytes=" + $utf8NoBom.GetByteCount($mergeText) + " merge_lines=" + $mergeLines + " path=build/app_search_merge_extracted.inc")

# 1c) 抽取任务 08 性能基准用的原应用直接匹配（APP DIRECT MATCH 标记之间，真实生产 Wox 匹配代码）。
$directBeginMarker = '// >>> APP DIRECT MATCH BEGIN'
$directEndMarker = '// <<< APP DIRECT MATCH END'
$directBeginIdx = $sourceText.IndexOf($directBeginMarker, [System.StringComparison]::Ordinal)
if ($directBeginIdx -lt 0) {
    Write-Output "ERROR: APP DIRECT MATCH BEGIN marker not found"
    exit 2
}
if ($sourceText.IndexOf($directBeginMarker, $directBeginIdx + 1, [System.StringComparison]::Ordinal) -ge 0) {
    Write-Output "ERROR: APP DIRECT MATCH BEGIN marker appears more than once"
    exit 2
}
$directContentStart = $sourceText.IndexOf("`n", $directBeginIdx)
if ($directContentStart -lt 0) {
    Write-Output "ERROR: malformed APP DIRECT MATCH BEGIN line"
    exit 2
}
$directContentStart++
$directEndIdx = $sourceText.IndexOf($directEndMarker, $directContentStart, [System.StringComparison]::Ordinal)
if ($directEndIdx -lt 0) {
    Write-Output "ERROR: APP DIRECT MATCH END marker not found"
    exit 2
}
if ($sourceText.IndexOf($directEndMarker, $directEndIdx + 1, [System.StringComparison]::Ordinal) -ge 0) {
    Write-Output "ERROR: APP DIRECT MATCH END marker appears more than once"
    exit 2
}
$directText = $sourceText.Substring($directContentStart, $directEndIdx - $directContentStart)
$directExtractedPath = Join-Path $buildDir 'app_direct_match_extracted.inc'
[System.IO.File]::WriteAllText($directExtractedPath, $directText, $utf8NoBom)
$directLines = ($directText -split "`n").Count
Write-Output ("EXTRACTED direct_bytes=" + $utf8NoBom.GetByteCount($directText) + " direct_lines=" + $directLines + " path=build/app_direct_match_extracted.inc")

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

    # 3) 运行测试：默认自检；-FixturesPath 跑拼音核心夹具；-AppSearchPath 跑应用搜索逻辑用例；-Benchmark 跑性能基准。
    $modeCount = 0
    if (-not [string]::IsNullOrWhiteSpace($FixturesPath)) { $modeCount++ }
    if (-not [string]::IsNullOrWhiteSpace($AppSearchPath)) { $modeCount++ }
    if ($Benchmark) { $modeCount++ }
    if ($modeCount -gt 1) {
        Write-Output "ERROR: -FixturesPath, -AppSearchPath and -Benchmark cannot be used together"
        exit 2
    }
    if (-not [string]::IsNullOrWhiteSpace($FixturesPath)) {
        & $exePath --fixtures $FixturesPath
    } elseif (-not [string]::IsNullOrWhiteSpace($AppSearchPath)) {
        & $exePath --app-search $AppSearchPath
    } elseif ($Benchmark) {
        if ([string]::IsNullOrWhiteSpace($BenchmarkOut)) {
            $BenchmarkOut = Join-Path $projectRoot 'docs\验收材料\性能基准原始数据.tsv'
        }
        $benchmarkDir = Split-Path -Parent $BenchmarkOut
        if (-not [string]::IsNullOrWhiteSpace($benchmarkDir)) {
            New-Item -ItemType Directory -Force -Path $benchmarkDir | Out-Null
        }
        & $exePath --benchmark $BenchmarkOut
    } else {
        & $exePath
    }
    $runExit = $LASTEXITCODE
    Write-Output ("RUN_EXIT=" + $runExit)
    exit $runExit
} finally {
    $env:TMP = $oldTmp
    $env:TEMP = $oldTemp
    $env:Path = $oldPath
}
