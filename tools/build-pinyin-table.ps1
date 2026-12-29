<#
.SYNOPSIS
  从固定版本的 pinyin-data 生成内嵌到 spotlight-launcher.wh.cpp 的紧凑拼音表。

.DESCRIPTION
  数据来源：mozillazg/pinyin-data（https://github.com/mozillazg/pinyin-data）
  固定提交：5294a278fbb187bd8fe966b7e83151e0416f22b3（v0.16.2）
  许可证：MIT（见 tools/pinyin-data/LICENSE）

  生成规则：
  1. 只保留汉字条目，跳过私用区（PUA）与非汉字；每个字保留源文件中的全部不同读音并去重。
  2. 带调拼音去掉声调符号（Unicode 组合用音符），ü/ǖ/ǘ/ǚ/ǜ（含大写）统一规范为 v，全部转小写 ASCII。
  3. 读音表按字典序排列；汉字条目按 Unicode 码点升序排列；输出确定、可重复。
  4. 只替换 spotlight-launcher.wh.cpp 中 PINYIN TABLE BEGIN/END 两行标记之间的内容，不改其它代码。
  5. 读写统一使用 UTF-8 无 BOM、LF 换行。

  运行方法（在项目根目录用 Windows PowerShell 5.1 执行）：
    powershell -NoProfile -ExecutionPolicy Bypass -File tools\build-pinyin-table.ps1
  只检查当前源码内的表是否与生成结果一致、不写回：
    powershell -NoProfile -ExecutionPolicy Bypass -File tools\build-pinyin-table.ps1 -Check
#>
param(
    [switch]$Check
)

$ErrorActionPreference = 'Stop'

$scriptRoot = $PSScriptRoot
$projectRoot = Split-Path -Parent $scriptRoot
$dataPath = Join-Path $projectRoot 'tools\pinyin-data\pinyin.txt'
$sourcePath = Join-Path $projectRoot 'spotlight-launcher.wh.cpp'
$utf8NoBom = New-Object System.Text.UTF8Encoding($false)

if (-not (Test-Path -LiteralPath $dataPath)) {
    throw "找不到词表数据：$dataPath"
}
if (-not (Test-Path -LiteralPath $sourcePath)) {
    throw "找不到源码：$sourcePath"
}

function Test-Pua([uint32]$cp) {
    if ($cp -ge 0xE000 -and $cp -le 0xF8FF) { return $true }
    if ($cp -ge 0xF0000 -and $cp -le 0x10FFFF) { return $true }
    return $false
}

function Test-Han([uint32]$cp) {
    # 〇（U+3007）、CJK 扩展 A-I、基本区、兼容表意文字、兼容扩展、扩展 G/H。
    if ($cp -eq 0x3007) { return $true }
    if ($cp -ge 0x3400 -and $cp -le 0x4DBF) { return $true }
    if ($cp -ge 0x4E00 -and $cp -le 0x9FFF) { return $true }
    if ($cp -ge 0xF900 -and $cp -le 0xFAFF) { return $true }
    if ($cp -ge 0x2F800 -and $cp -le 0x2FA1F) { return $true }
    if ($cp -ge 0x20000 -and $cp -le 0x2EE5F) { return $true }
    if ($cp -ge 0x30000 -and $cp -le 0x323AF) { return $true }
    return $false
}

function Normalize-Pinyin([string]$value) {
    $sb = New-Object System.Text.StringBuilder
    foreach ($ch in $value.ToCharArray()) {
        $lower = [char]::ToLowerInvariant($ch)
        # ü 及带声调的 ü 一律规范成 v（必须在分解组合音符之前处理）
        if ($lower -eq [char]0x00FC -or $lower -eq [char]0x01D6 -or
            $lower -eq [char]0x01D8 -or $lower -eq [char]0x01DA -or
            $lower -eq [char]0x01DC) {
            [void]$sb.Append('v')
            continue
        }
        $decomposed = ([string]$lower).Normalize([System.Text.NormalizationForm]::FormD)
        foreach ($dc in $decomposed.ToCharArray()) {
            $cat = [System.Globalization.CharUnicodeInfo]::GetUnicodeCategory($dc)
            if ($cat -eq [System.Globalization.UnicodeCategory]::NonSpacingMark) {
                continue
            }
            [void]$sb.Append([char]::ToLowerInvariant($dc))
        }
    }
    return $sb.ToString()
}

function Append-ValueLines {
    param(
        [System.Text.StringBuilder]$Builder,
        [System.Collections.Generic.List[string]]$Values,
        [int]$PerLine = 20
    )
    for ($i = 0; $i -lt $Values.Count; $i++) {
        if (($i % $PerLine) -eq 0) {
            [void]$Builder.Append('    ')
        }
        [void]$Builder.Append($Values[$i])
        if ($i -lt ($Values.Count - 1)) {
            [void]$Builder.Append(',')
        }
        if ((($i % $PerLine) -eq ($PerLine - 1)) -or ($i -eq ($Values.Count - 1))) {
            [void]$Builder.Append("`n")
        } elseif ($i -lt ($Values.Count - 1)) {
            [void]$Builder.Append(' ')
        }
    }
}

# ---- 1. 读取并解析固定词表 ----
$dataText = [System.IO.File]::ReadAllText($dataPath, [System.Text.Encoding]::UTF8)
$dataLines = $dataText -split "`r?`n"
$lineRegex = [regex]'^U\+([0-9A-Fa-f]+):\s*([^#]*?)\s*#\s*(.*)$'

$entries = New-Object System.Collections.Generic.List[object]
$skippedPua = 0
$skippedNonHan = 0
$skippedNoReading = 0

foreach ($line in $dataLines) {
    $trimmed = $line.Trim()
    if ($trimmed.Length -eq 0) { continue }
    if ($trimmed.StartsWith('#')) { continue }
    $m = $lineRegex.Match($line)
    if (-not $m.Success) {
        throw "无法解析 pinyin.txt 行：$line"
    }
    $cp = [Convert]::ToUInt32($m.Groups[1].Value, 16)
    if (Test-Pua $cp) {
        $skippedPua++
        continue
    }
    if (-not (Test-Han $cp)) {
        $skippedNonHan++
        continue
    }
    $readingSet = New-Object 'System.Collections.Generic.HashSet[string]' ([System.StringComparer]::Ordinal)
    foreach ($part in $m.Groups[2].Value.Split(',')) {
        $raw = $part.Trim()
        if ($raw.Length -eq 0) { continue }
        $norm = Normalize-Pinyin $raw
        if ($norm.Length -eq 0 -or $norm -notmatch '^[a-z]+$') {
            throw ("字 U+{0:X} 的读音 '{1}' 规范化后不是合法 ASCII 拼音：'{2}'" -f $cp, $raw, $norm)
        }
        [void]$readingSet.Add($norm)
    }
    if ($readingSet.Count -eq 0) {
        $skippedNoReading++
        continue
    }
    $readings = New-Object 'System.Collections.Generic.List[string]'
    foreach ($r in $readingSet) { $readings.Add($r) }
    $entries.Add([pscustomobject]@{
        CodePoint = $cp
        Readings  = $readings.ToArray()
    })
}

if ($entries.Count -eq 0) {
    throw 'pinyin.txt 中没有解析到任何可用汉字条目'
}

$sortedEntries = @($entries | Sort-Object -Property CodePoint)

# ---- 2. 建立全字表共用的音节表（按 ASCII 字典序确定 ID） ----
$syllableSet = New-Object 'System.Collections.Generic.HashSet[string]' ([System.StringComparer]::Ordinal)
foreach ($e in $sortedEntries) {
    foreach ($r in $e.Readings) { [void]$syllableSet.Add($r) }
}
$syllables = New-Object 'System.Collections.Generic.List[string]'
foreach ($s in $syllableSet) { $syllables.Add($s) }
$syllables.Sort([System.StringComparer]::Ordinal)

$syllableIndex = New-Object 'System.Collections.Generic.Dictionary[string,int]' ([System.StringComparer]::Ordinal)
for ($i = 0; $i -lt $syllables.Count; $i++) {
    $syllableIndex[$syllables[$i]] = $i
}

# ---- 3. 生成紧凑数组（码点、元数据、读音 ID 池） ----
$cpValues = New-Object 'System.Collections.Generic.List[string]'
$metaValues = New-Object 'System.Collections.Generic.List[string]'
$idValues = New-Object 'System.Collections.Generic.List[string]'
$allIds = New-Object 'System.Collections.Generic.List[uint16]'
$maxReadings = 0

foreach ($e in $sortedEntries) {
    $ids = New-Object 'System.Collections.Generic.List[int]'
    foreach ($r in $e.Readings) {
        $id = $syllableIndex[$r]
        if (-not $ids.Contains($id)) { $ids.Add($id) }
    }
    $ids.Sort()
    if ($ids.Count -gt 15) {
        throw ("字 U+{0:X} 的不同读音超过 15 个，无法装入 4 位计数" -f $e.CodePoint)
    }
    if ($ids.Count -gt $maxReadings) { $maxReadings = $ids.Count }
    $offset = $allIds.Count
    if ($offset -gt 0x0FFFFFFF) {
        throw '读音 ID 池偏移超过打包范围'
    }
    foreach ($id in $ids) { $allIds.Add([uint16]$id) }
    $meta = ([uint32]$offset -shl 4) -bor [uint32]$ids.Count
    $cpValues.Add(('0x{0:X}' -f $e.CodePoint))
    $metaValues.Add(([string]$meta))
}
foreach ($id in $allIds) { $idValues.Add(([string]$id)) }

# ---- 4. 拼出生成表文本（UTF-8 无 BOM，LF 换行） ----
$gen = New-Object System.Text.StringBuilder
[void]$gen.Append("// 本表由 tools/build-pinyin-table.ps1 从 tools/pinyin-data/pinyin.txt 自动生成，请勿手工修改。`n")
[void]$gen.Append("// 数据来源：mozillazg/pinyin-data，提交 5294a278fbb187bd8fe966b7e83151e0416f22b3（v0.16.2），许可证 MIT。`n")
[void]$gen.Append("// 规则：只保留汉字；去声调；ü/ǖ/ǘ/ǚ/ǜ 统一为 v；全小写 ASCII；每字保留全部不同读音并按码点升序。`n")
[void]$gen.Append(("// 统计：汉字 {0} 个，不同读音 {1} 个，读音关联 {2} 条；单字最多读音 {3} 个。`n" -f `
    $sortedEntries.Count, $syllables.Count, $allIds.Count, $maxReadings))

[void]$gen.Append("static const char* const kPinyinSyllables[] = {`n")
$syllableStrings = New-Object 'System.Collections.Generic.List[string]'
foreach ($s in $syllables) { $syllableStrings.Add(('"' + $s + '"')) }
Append-ValueLines -Builder $gen -Values $syllableStrings -PerLine 12
[void]$gen.Append("};`n")
[void]$gen.Append(("static const size_t kPinyinSyllableCount = {0};`n" -f $syllables.Count))

[void]$gen.Append("static const uint16_t kPinyinReadingIds[] = {`n")
Append-ValueLines -Builder $gen -Values $idValues -PerLine 20
[void]$gen.Append("};`n")

[void]$gen.Append("static const uint32_t kPinyinCodePoints[] = {`n")
Append-ValueLines -Builder $gen -Values $cpValues -PerLine 16
[void]$gen.Append("};`n")

[void]$gen.Append("static const uint32_t kPinyinMeta[] = {`n")
Append-ValueLines -Builder $gen -Values $metaValues -PerLine 20
[void]$gen.Append("};`n")
[void]$gen.Append(("static const size_t kPinyinEntryCount = {0};`n" -f $sortedEntries.Count))

$tableBody = $gen.ToString()

# ---- 5. 写入或校验源码中的表标记区间 ----
$sourceText = [System.IO.File]::ReadAllText($sourcePath, [System.Text.Encoding]::UTF8)
$beginMarker = '// >>> PINYIN TABLE BEGIN'
$endMarker = '// <<< PINYIN TABLE END'

$beginIdx = $sourceText.IndexOf($beginMarker, [System.StringComparison]::Ordinal)
if ($beginIdx -lt 0) { throw "源码中找不到表起始标记：$beginMarker" }
if ($sourceText.IndexOf($beginMarker, $beginIdx + 1, [System.StringComparison]::Ordinal) -ge 0) {
    throw '源码中表起始标记出现多次'
}
$contentStart = $sourceText.IndexOf("`n", $beginIdx)
if ($contentStart -lt 0) { throw '表起始标记行没有换行' }
$contentStart++
$endIdx = $sourceText.IndexOf($endMarker, $contentStart, [System.StringComparison]::Ordinal)
if ($endIdx -lt 0) { throw "源码中找不到表结束标记：$endMarker" }
if ($sourceText.IndexOf($endMarker, $endIdx + 1, [System.StringComparison]::Ordinal) -ge 0) {
    throw '源码中表结束标记出现多次'
}
$existingBody = $sourceText.Substring($contentStart, $endIdx - $contentStart)

$oldBytes = $utf8NoBom.GetByteCount($sourceText)
$newSource = $sourceText.Substring(0, $contentStart) + $tableBody + $sourceText.Substring($endIdx)
$newBytes = $utf8NoBom.GetByteCount($newSource)

if ($Check) {
    if ($existingBody -ceq $tableBody) {
        Write-Output ("TABLE_UP_TO_DATE entries={0} syllables={1} reading_links={2} source_bytes={3}" -f `
            $sortedEntries.Count, $syllables.Count, $allIds.Count, $oldBytes)
        exit 0
    }
    Write-Output ("TABLE_OUT_OF_DATE entries={0} syllables={1} reading_links={2} source_bytes={3}" -f `
        $sortedEntries.Count, $syllables.Count, $allIds.Count, $oldBytes)
    exit 1
}

[System.IO.File]::WriteAllText($sourcePath, $newSource, $utf8NoBom)
$sha = [System.Security.Cryptography.SHA256]::Create()
$hashBytes = $sha.ComputeHash($utf8NoBom.GetBytes($newSource))
$hashHex = -join ($hashBytes | ForEach-Object { $_.ToString('x2') })
$sha.Dispose()

Write-Output ("TABLE_WRITTEN entries={0} syllables={1} reading_links={2} max_readings={3} skipped_pua={4} skipped_nonhan={5} skipped_no_reading={6} source_bytes_before={7} source_bytes_after={8} sha256={9}" -f `
    $sortedEntries.Count, $syllables.Count, $allIds.Count, $maxReadings, $skippedPua, $skippedNonHan, $skippedNoReading, $oldBytes, $newBytes, $hashHex)
