<#
.SYNOPSIS
    检查 spotlight-launcher.wh.cpp 的 Windhawk 官方本地化是否完整（任务 07A）。

.DESCRIPTION
    只读源码，不改写源码。检查内容：
    1. WindhawkModSettings 块中每个分组都有 $name:zh-CN，每个设置都有 $name:zh-CN；
    2. 每条英文 $description 都有对应的非空 $description:zh-CN；
    3. 每组 $options 都有 $options:zh-CN，且中英文冒号前的选项键集合完全一致、无重复、无遗漏；
    4. 元数据 @name:zh-CN 为 Spotlight Launcher (Pinyin)，@description:zh-CN 为非空中文简介；
    5. 没有多出或缺少中文项（按分组键、设置键逐项配对，而不是只数行数）。

    本脚本兼容 Windows PowerShell 5.1，自身须以 UTF-8 带 BOM 保存；
    源码按 UTF-8 读取（源码文件本身为 UTF-8 无 BOM）；控制台输出全部为 ASCII；
    如果传入 -ReportPath，则报告文件以 UTF-8 无 BOM 写入。

.PARAMETER SourcePath
    要检查的 .wh.cpp 路径。默认取本脚本上一级目录中的 spotlight-launcher.wh.cpp。

.PARAMETER ReportPath
    可选。把本次检查的输出写入该文本文件（UTF-8 无 BOM）。

.EXAMPLE
    powershell -NoProfile -ExecutionPolicy Bypass -File tools\check-localization.ps1

.EXAMPLE
    powershell -NoProfile -ExecutionPolicy Bypass -File tools\check-localization.ps1 -SourcePath build\test_copy.wh.cpp
#>
param(
    [string]$SourcePath = '',
    [string]$ReportPath = ''
)

$ErrorActionPreference = 'Stop'

# ---------------------------------------------------------------------------
# 全局状态：错误清单、统计数字、当前解析位置
# ---------------------------------------------------------------------------
$script:errors = New-Object System.Collections.ArrayList
$script:extraCheckCount = 0

function Add-CheckError {
    param([string]$Message)
    [void]$script:errors.Add($Message)
}

function Test-HasCjk {
    param([string]$Text)
    if ([string]::IsNullOrEmpty($Text)) { return $false }
    return ($Text -match '[\u4e00-\u9fff]')
}

function New-NameInfo {
    return @{
        Key      = ''
        Line     = 0
        Name     = ''
        NameSet  = $false
        NameLine = 0
        NameZh   = ''
        NameZhSet = $false
        NameZhLine = 0
    }
}

# ---------------------------------------------------------------------------
# 定位脚本与源码；读取源码（UTF-8，源码为无 BOM 的 UTF-8）
# ---------------------------------------------------------------------------
$scriptDir = $PSScriptRoot
if ([string]::IsNullOrWhiteSpace($scriptDir)) {
    $scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
}

if ([string]::IsNullOrWhiteSpace($SourcePath)) {
    $SourcePath = Join-Path (Split-Path -Parent $scriptDir) 'spotlight-launcher.wh.cpp'
}
elseif (-not [System.IO.Path]::IsPathRooted($SourcePath)) {
    $SourcePath = Join-Path (Get-Location).Path $SourcePath
}
$SourcePath = [System.IO.Path]::GetFullPath($SourcePath)

if (-not (Test-Path -LiteralPath $SourcePath)) {
    Write-Output ("ERROR line=0 source file not found: " + $SourcePath)
    Write-Output 'LOCALIZATION_SETTINGS_FAILED errors=1'
    exit 1
}

$sourceText = [System.IO.File]::ReadAllText($SourcePath, [System.Text.Encoding]::UTF8)
if ($sourceText.Length -gt 0 -and [int][char]$sourceText[0] -eq 0xFEFF) {
    # 去掉可能存在的 BOM 字符，避免第一行匹配失败
    $sourceText = $sourceText.Substring(1)
}
$lines = $sourceText -split "\r\n|\n|\r"

# ---------------------------------------------------------------------------
# 一、元数据本地化检查
# ---------------------------------------------------------------------------
$metaStart = -1
$metaEnd = -1
for ($i = 0; $i -lt $lines.Count; $i++) {
    if ($lines[$i] -match '^\s*//\s*==WindhawkMod==\s*$') { $metaStart = $i; continue }
    if ($metaStart -ge 0 -and $lines[$i] -match '^\s*//\s*==/WindhawkMod==\s*$') { $metaEnd = $i; break }
}
if ($metaStart -lt 0 -or $metaEnd -lt 0) {
    Add-CheckError 'ERROR line=0 metadata block ==WindhawkMod== not found'
    $metaStart = 0
    $metaEnd = -1
}

$metaEntries = New-Object System.Collections.ArrayList
for ($i = $metaStart + 1; $i -lt $metaEnd; $i++) {
    $lineNo = $i + 1
    $line = $lines[$i]
    if ($line -match '^\s*//\s*@(?<key>[A-Za-z0-9_-]+)(?::(?<lang>[^:\s]+))?\s+(?<value>.*)$') {
        $entry = [pscustomobject]@{
            Key     = $Matches['key']
            Lang    = [string]$Matches['lang']
            Value   = $Matches['value'].Trim()
            Line    = $lineNo
        }
        [void]$metaEntries.Add($entry)
        # 只支持 zh-CN；发现其它语言的本地化行时明确报错
        if (-not [string]::IsNullOrEmpty($entry.Lang) -and ($entry.Key -ceq 'name' -or $entry.Key -ceq 'description' -or $entry.Key -ceq 'author')) {
            if ($entry.Lang -cne 'zh-CN') {
                Add-CheckError ("ERROR line=$lineNo metadata @{0}:{1} uses unsupported language (only zh-CN is allowed)" -f $entry.Key, $entry.Lang)
            }
        }
    }
}

$baseMeta = @{}
$zhMeta = @{}
foreach ($e in $metaEntries) {
    if ([string]::IsNullOrEmpty($e.Lang)) {
        if (-not $baseMeta.ContainsKey($e.Key)) { $baseMeta[$e.Key] = New-Object System.Collections.ArrayList }
        [void]$baseMeta[$e.Key].Add($e)
    }
    elseif ($e.Lang -ceq 'zh-CN') {
        if (-not $zhMeta.ContainsKey($e.Key)) { $zhMeta[$e.Key] = New-Object System.Collections.ArrayList }
        [void]$zhMeta[$e.Key].Add($e)
    }
}

foreach ($requiredBase in @('id', 'name', 'description', 'version')) {
    if (-not $baseMeta.ContainsKey($requiredBase) -or $baseMeta[$requiredBase].Count -eq 0) {
        Add-CheckError ("ERROR line=1 metadata @{0} is missing" -f $requiredBase)
    }
}
foreach ($requiredBase in @('name', 'description')) {
    if ($baseMeta.ContainsKey($requiredBase) -and $baseMeta[$requiredBase].Count -gt 1) {
        Add-CheckError ("ERROR line={0} metadata @{1} appears {2} times" -f $baseMeta[$requiredBase][1].Line, $requiredBase, $baseMeta[$requiredBase].Count)
    }
}

$nameZhCount = 0
$descZhCount = 0
if (-not $zhMeta.ContainsKey('name') -or $zhMeta['name'].Count -eq 0) {
    Add-CheckError 'ERROR line=1 metadata @name:zh-CN is missing'
}
else {
    $nameZhCount = $zhMeta['name'].Count
    if ($nameZhCount -gt 1) {
        Add-CheckError ("ERROR line={0} metadata @name:zh-CN appears {1} times" -f $zhMeta['name'][1].Line, $nameZhCount)
    }
    $entry = $zhMeta['name'][0]
    if ($entry.Value -cne 'Spotlight Launcher (Pinyin)') {
        Add-CheckError ("ERROR line={0} metadata @name:zh-CN must be exactly 'Spotlight Launcher (Pinyin)'" -f $entry.Line)
    }
}

if (-not $zhMeta.ContainsKey('description') -or $zhMeta['description'].Count -eq 0) {
    Add-CheckError 'ERROR line=1 metadata @description:zh-CN is missing'
}
else {
    $descZhCount = $zhMeta['description'].Count
    if ($descZhCount -gt 1) {
        Add-CheckError ("ERROR line={0} metadata @description:zh-CN appears {1} times" -f $zhMeta['description'][1].Line, $descZhCount)
    }
    $entry = $zhMeta['description'][0]
    if ([string]::IsNullOrWhiteSpace($entry.Value)) {
        Add-CheckError ("ERROR line={0} metadata @description:zh-CN is empty" -f $entry.Line)
    }
    elseif (-not (Test-HasCjk $entry.Value)) {
        Add-CheckError ("ERROR line={0} metadata @description:zh-CN does not contain Chinese text" -f $entry.Line)
    }
}

# ---------------------------------------------------------------------------
# 二、设置块（WindhawkModSettings）解析
#     结构约定（当前源码实际缩进）：
#       0 空格  - GroupKey:        分组
#       2 空格  - SettingKey:      分组下的设置
#       2 空格    $name: ...       分组的名称
#       4 空格    $name: ...       设置的名称/说明/选项注解
#       4 空格    $options:
#       6 空格      - key: label   下拉选项（冒号前是内部值，冒号后是显示文字）
# ---------------------------------------------------------------------------
$setStart = -1
$setEnd = -1
for ($i = 0; $i -lt $lines.Count; $i++) {
    if ($lines[$i] -match '^\s*//\s*==WindhawkModSettings==\s*$') { $setStart = $i; continue }
    if ($setStart -ge 0 -and $lines[$i] -match '^\s*//\s*==/WindhawkModSettings==\s*$') { $setEnd = $i; break }
}
if ($setStart -lt 0 -or $setEnd -lt 0) {
    Add-CheckError 'ERROR line=0 settings block ==WindhawkModSettings== not found'
    $setStart = 0
    $setEnd = -1
}

$contentStart = -1
$contentEnd = -1
for ($i = $setStart + 1; $i -lt $setEnd; $i++) {
    $t = $lines[$i].Trim()
    if ($contentStart -lt 0 -and $t -eq '/*') { $contentStart = $i + 1; continue }
    if ($contentStart -ge 0 -and $t -eq '*/') { $contentEnd = $i - 1; break }
}
if ($contentStart -lt 0 -or $contentEnd -lt 0) {
    Add-CheckError 'ERROR line=0 settings block comment /* ... */ not found'
}

$groups = New-Object System.Collections.ArrayList
$currentGroup = $null
$currentSetting = $null
$currentOptionTarget = $null

for ($i = $contentStart; $i -le $contentEnd; $i++) {
    $lineNo = $i + 1
    $line = $lines[$i]
    if ($line.Trim().Length -eq 0) { continue }
    $indent = $line.Length - $line.TrimStart(' ').Length
    $trim = $line.TrimStart(' ')
    if ($trim.StartsWith('#')) { continue }

    # 下拉选项条目：位于 $options / $options:zh-CN 之后，缩进 6
    if ($indent -eq 6 -and $null -ne $currentOptionTarget -and $trim -match '^-\s+(?<key>[^:]+?):\s*(?<label>.*)$') {
        $optKey = $Matches['key'].Trim()
        $optLabel = $Matches['label'].Trim()
        [void]$currentOptionTarget.Add([pscustomobject]@{
            Key   = $optKey
            Label = $optLabel
            Line  = $lineNo
        })
        continue
    }

    # 注解行：$name / $name:zh-CN / $description / $description:zh-CN / $options / $options:zh-CN
    if ($trim -match '^\$(?<base>[A-Za-z]+)(?::(?<lang>[A-Za-z]+(?:-[A-Za-z]+)*))?:\s*(?<value>.*)$') {
        $base = $Matches['base']
        $lang = [string]$Matches['lang']
        $value = $Matches['value'].Trim()
        $currentOptionTarget = $null

        if (-not [string]::IsNullOrEmpty($lang) -and $lang -cne 'zh-CN') {
            Add-CheckError ("ERROR line={0} setting annotation `${1}:{2} uses unsupported language (only zh-CN is allowed)" -f $lineNo, $base, $lang)
        }

        if ($base -ceq 'name') {
            if ($indent -eq 2) {
                if ($null -eq $currentGroup) {
                    Add-CheckError ("ERROR line={0} group-level `${1} appears before any group" -f $lineNo, $base)
                }
                elseif ([string]::IsNullOrEmpty($lang)) {
                    if ($currentGroup.NameSet) { Add-CheckError ("ERROR line={0} group={1} duplicate `$name" -f $lineNo, $currentGroup.Key) }
                    else { $currentGroup.NameSet = $true; $currentGroup.Name = $value; $currentGroup.NameLine = $lineNo }
                }
                elseif ($lang -ceq 'zh-CN') {
                    if ($currentGroup.NameZhSet) { Add-CheckError ("ERROR line={0} group={1} duplicate `$name:zh-CN" -f $lineNo, $currentGroup.Key) }
                    else { $currentGroup.NameZhSet = $true; $currentGroup.NameZh = $value; $currentGroup.NameZhLine = $lineNo }
                }
            }
            elseif ($indent -eq 4 -and $null -ne $currentSetting) {
                if ([string]::IsNullOrEmpty($lang)) {
                    if ($currentSetting.NameSet) { Add-CheckError ("ERROR line={0} setting={1}.{2} duplicate `$name" -f $lineNo, $currentGroup.Key, $currentSetting.Key) }
                    else { $currentSetting.NameSet = $true; $currentSetting.Name = $value; $currentSetting.NameLine = $lineNo }
                }
                elseif ($lang -ceq 'zh-CN') {
                    if ($currentSetting.NameZhSet) { Add-CheckError ("ERROR line={0} setting={1}.{2} duplicate `$name:zh-CN" -f $lineNo, $currentGroup.Key, $currentSetting.Key) }
                    else { $currentSetting.NameZhSet = $true; $currentSetting.NameZh = $value; $currentSetting.NameZhLine = $lineNo }
                }
            }
            else {
                Add-CheckError ("ERROR line={0} `$name annotation at unexpected indentation={1}" -f $lineNo, $indent)
            }
        }
        elseif ($base -ceq 'description') {
            if ($indent -eq 4 -and $null -ne $currentSetting) {
                if ([string]::IsNullOrEmpty($lang)) {
                    if ($currentSetting.DescSet) { Add-CheckError ("ERROR line={0} setting={1}.{2} duplicate `$description" -f $lineNo, $currentGroup.Key, $currentSetting.Key) }
                    else { $currentSetting.DescSet = $true; $currentSetting.Desc = $value; $currentSetting.DescLine = $lineNo }
                }
                elseif ($lang -ceq 'zh-CN') {
                    if ($currentSetting.DescZhSet) { Add-CheckError ("ERROR line={0} setting={1}.{2} duplicate `$description:zh-CN" -f $lineNo, $currentGroup.Key, $currentSetting.Key) }
                    else { $currentSetting.DescZhSet = $true; $currentSetting.DescZh = $value; $currentSetting.DescZhLine = $lineNo }
                }
            }
            else {
                Add-CheckError ("ERROR line={0} `$description annotation at unexpected indentation={1}" -f $lineNo, $indent)
            }
        }
        elseif ($base -ceq 'options') {
            if ($indent -eq 4 -and $null -ne $currentSetting) {
                if ([string]::IsNullOrEmpty($lang)) {
                    if ($currentSetting.HasOptions) { Add-CheckError ("ERROR line={0} setting={1}.{2} duplicate `$options" -f $lineNo, $currentGroup.Key, $currentSetting.Key) }
                    else { $currentSetting.HasOptions = $true; $currentSetting.OptionsLine = $lineNo; $currentOptionTarget = $currentSetting.Options }
                }
                elseif ($lang -ceq 'zh-CN') {
                    if ($currentSetting.HasOptionsZh) { Add-CheckError ("ERROR line={0} setting={1}.{2} duplicate `$options:zh-CN" -f $lineNo, $currentGroup.Key, $currentSetting.Key) }
                    else { $currentSetting.HasOptionsZh = $true; $currentSetting.OptionsZhLine = $lineNo; $currentOptionTarget = $currentSetting.OptionsZh }
                }
            }
            else {
                Add-CheckError ("ERROR line={0} `$options annotation at unexpected indentation={1}" -f $lineNo, $indent)
            }
        }
        # 其它注解（例如未来 Windhawk 新增的 $format 等）不属于本地化检查范围，忽略。
        continue
    }

    # 分组或设置标题行
    if ($trim -match '^-\s+(?<key>[A-Za-z0-9_]+):\s*(?<value>.*)$') {
        $itemKey = $Matches['key']
        $currentOptionTarget = $null
        if ($indent -eq 0) {
            $grp = [pscustomobject]@{
                Key         = $itemKey
                Line        = $lineNo
                Name        = ''
                NameSet     = $false
                NameLine    = 0
                NameZh      = ''
                NameZhSet   = $false
                NameZhLine  = 0
                Settings    = New-Object System.Collections.ArrayList
            }
            [void]$groups.Add($grp)
            $currentGroup = $grp
            $currentSetting = $null
            continue
        }
        elseif ($indent -eq 2) {
            if ($null -eq $currentGroup) {
                Add-CheckError ("ERROR line={0} setting '{1}' appears before any group" -f $lineNo, $itemKey)
                continue
            }
            $st = [pscustomobject]@{
                Key            = $itemKey
                Line           = $lineNo
                Name           = ''
                NameSet        = $false
                NameLine       = 0
                NameZh         = ''
                NameZhSet      = $false
                NameZhLine     = 0
                Desc           = ''
                DescSet        = $false
                DescLine       = 0
                DescZh         = ''
                DescZhSet      = $false
                DescZhLine     = 0
                HasOptions     = $false
                OptionsLine    = 0
                HasOptionsZh   = $false
                OptionsZhLine  = 0
                Options        = New-Object System.Collections.ArrayList
                OptionsZh      = New-Object System.Collections.ArrayList
            }
            [void]$currentGroup.Settings.Add($st)
            $currentSetting = $st
            continue
        }
        else {
            Add-CheckError ("ERROR line={0} unexpected item '{1}' at indentation={2}" -f $lineNo, $itemKey, $indent)
            continue
        }
    }

    Add-CheckError ("ERROR line={0} unrecognized non-empty line inside settings block (indent={1})" -f $lineNo, $indent)
}

# ---------------------------------------------------------------------------
# 三、逐项校验与统计
# ---------------------------------------------------------------------------
$stats = [ordered]@{
    Groups          = 0
    GroupNamesZh    = 0
    Settings        = 0
    SettingNamesZh  = 0
    Descriptions    = 0
    DescriptionsZh  = 0
    OptionSets      = 0
    OptionSetsZh    = 0
    OptionsEn       = 0
    OptionsZh       = 0
}

$detailLines = New-Object System.Collections.ArrayList

foreach ($g in $groups) {
    $stats.Groups++
    if (-not $g.NameSet -or [string]::IsNullOrWhiteSpace($g.Name)) {
        Add-CheckError ("ERROR line={0} group={1} missing `$name" -f $g.Line, $g.Key)
    }
    if (-not $g.NameZhSet -or [string]::IsNullOrWhiteSpace($g.NameZh)) {
        Add-CheckError ("ERROR line={0} group={1} missing `$name:zh-CN" -f $g.Line, $g.Key)
    }
    else {
        $stats.GroupNamesZh++
        if (-not (Test-HasCjk $g.NameZh)) {
            Add-CheckError ("ERROR line={0} group={1} `$name:zh-CN contains no Chinese text" -f $g.NameZhLine, $g.Key)
        }
    }

    $groupSettings = $g.Settings.Count
    $groupNamesZh = 0
    $groupDescZh = 0

    foreach ($s in $g.Settings) {
        $stats.Settings++
        $fullKey = $g.Key + '.' + $s.Key

        if (-not $s.NameSet -or [string]::IsNullOrWhiteSpace($s.Name)) {
            Add-CheckError ("ERROR line={0} setting={1} missing `$name" -f $s.Line, $fullKey)
        }
        if (-not $s.NameZhSet -or [string]::IsNullOrWhiteSpace($s.NameZh)) {
            Add-CheckError ("ERROR line={0} setting={1} missing `$name:zh-CN" -f $s.Line, $fullKey)
        }
        else {
            $stats.SettingNamesZh++
            $groupNamesZh++
            if (-not (Test-HasCjk $s.NameZh)) {
                Add-CheckError ("ERROR line={0} setting={1} `$name:zh-CN contains no Chinese text" -f $s.NameZhLine, $fullKey)
            }
            if (-not $s.NameSet) {
                Add-CheckError ("ERROR line={0} setting={1} has `$name:zh-CN but no English `$name" -f $s.NameZhLine, $fullKey)
            }
        }

        if ($s.DescSet) {
            $stats.Descriptions++
            if (-not $s.DescZhSet -or [string]::IsNullOrWhiteSpace($s.DescZh)) {
                Add-CheckError ("ERROR line={0} setting={1} missing `$description:zh-CN" -f $s.DescLine, $fullKey)
            }
            else {
                $stats.DescriptionsZh++
                $groupDescZh++
                if (-not (Test-HasCjk $s.DescZh)) {
                    Add-CheckError ("ERROR line={0} setting={1} `$description:zh-CN contains no Chinese text" -f $s.DescZhLine, $fullKey)
                }
            }
        }
        elseif ($s.DescZhSet) {
            Add-CheckError ("ERROR line={0} setting={1} has `$description:zh-CN but no English `$description" -f $s.DescZhLine, $fullKey)
        }
        else {
            # 当前源码中每个设置都应该有英文说明；缺失时也要提醒，防止漏项
            Add-CheckError ("ERROR line={0} setting={1} missing English `$description" -f $s.Line, $fullKey)
        }

        if ($s.HasOptions) {
            $stats.OptionSets++
            if (-not $s.HasOptionsZh) {
                Add-CheckError ("ERROR line={0} setting={1} missing `$options:zh-CN" -f $s.OptionsLine, $fullKey)
            }
            else {
                $stats.OptionSetsZh++
            }
        }
        elseif ($s.HasOptionsZh) {
            Add-CheckError ("ERROR line={0} setting={1} has `$options:zh-CN but no English `$options" -f $s.OptionsZhLine, $fullKey)
        }

        if ($s.HasOptions -and $s.HasOptionsZh) {
            $stats.OptionsEn += $s.Options.Count
            $stats.OptionsZh += $s.OptionsZh.Count

            # 检查英文选项重复与空标签
            $enMap = @{}
            foreach ($opt in $s.Options) {
                if ($enMap.ContainsKey($opt.Key)) {
                    Add-CheckError ("ERROR line={0} setting={1} duplicate option key '{2}' in `$options" -f $opt.Line, $fullKey, $opt.Key)
                }
                else {
                    $enMap[$opt.Key] = $opt
                }
                if ([string]::IsNullOrWhiteSpace($opt.Label)) {
                    Add-CheckError ("ERROR line={0} setting={1} option key '{2}' has empty English label" -f $opt.Line, $fullKey, $opt.Key)
                }
            }

            # 检查中文选项重复与空标签
            $zhMap = @{}
            foreach ($opt in $s.OptionsZh) {
                if ($zhMap.ContainsKey($opt.Key)) {
                    Add-CheckError ("ERROR line={0} setting={1} duplicate option key '{2}' in `$options:zh-CN" -f $opt.Line, $fullKey, $opt.Key)
                }
                else {
                    $zhMap[$opt.Key] = $opt
                }
                if ([string]::IsNullOrWhiteSpace($opt.Label)) {
                    Add-CheckError ("ERROR line={0} setting={1} option key '{2}' has empty zh-CN label" -f $opt.Line, $fullKey, $opt.Key)
                }
            }

            # 集合比较：英文键必须全部出现在中文里，中文里也不能多出英文没有的键
            foreach ($k in $enMap.Keys) {
                if (-not $zhMap.ContainsKey($k)) {
                    Add-CheckError ("ERROR line={0} setting={1} `$options:zh-CN missing option key '{2}'" -f $s.OptionsZhLine, $fullKey, $k)
                }
            }
            foreach ($k in $zhMap.Keys) {
                if (-not $enMap.ContainsKey($k)) {
                    Add-CheckError ("ERROR line={0} setting={1} `$options:zh-CN has unexpected option key '{2}'" -f $zhMap[$k].Line, $fullKey, $k)
                }
            }

            # 顺序对照只用于报告，不作为错误（Windhawk 允许各语言选项顺序不同）
            $enOrder = @($s.Options | ForEach-Object { $_.Key })
            $zhOrder = @($s.OptionsZh | ForEach-Object { $_.Key })
            $orderMatch = (($enOrder -join ',') -ceq ($zhOrder -join ','))
            $setMatch = ($enMap.Count -eq $zhMap.Count)
            foreach ($k in $enMap.Keys) { if (-not $zhMap.ContainsKey($k)) { $setMatch = $false } }
            $setText = 'no'
            if ($setMatch) { $setText = 'yes' }
            $orderText = 'no'
            if ($orderMatch) { $orderText = 'yes' }
            [void]$detailLines.Add(("OPTIONS setting={0} en={1} zh={2} keys_match={3} order_match={4}" -f $fullKey, $s.Options.Count, $s.OptionsZh.Count, $setText, $orderText))
        }
        elseif ($s.HasOptions) {
            $stats.OptionsEn += $s.Options.Count
        }
    }

    [void]$detailLines.Add(("GROUP {0} settings={1} names_zh={2} descriptions_zh={3}" -f $g.Key, $groupSettings, $groupNamesZh, $groupDescZh))
}

# ---------------------------------------------------------------------------
# 四、扩展点：任务 07C、07D 在此追加“启动器文字词条”检查
#     只允许增加检查，不要削弱上面的设置/元数据检查。
# ---------------------------------------------------------------------------
function Invoke-LauncherTextChecks {
    param(
        [string]$Text,
        [string[]]$SourceLines
    )
    # 任务 07C 起：解析启动器自绘文案的成对词条表（// >>> L10N TABLE BEGIN / END 之间）。
    # 每条格式固定为：X(枚举名, L"稳定键", L"英文", L"简体中文")，07D 可在同一张表继续追加。
    # 只增加检查，不削弱上面的设置/元数据检查；所有失败都通过 Add-CheckError 计入总错误数。
    $tblStart = -1
    $tblEnd = -1
    for ($i = 0; $i -lt $SourceLines.Count; $i++) {
        if ($SourceLines[$i] -match '^\s*//\s*>>>\s*L10N TABLE BEGIN\s*$') { $tblStart = $i; continue }
        if ($tblStart -ge 0 -and $SourceLines[$i] -match '^\s*//\s*<<<\s*L10N TABLE END\s*$') { $tblEnd = $i; break }
    }
    if ($tblStart -lt 0 -or $tblEnd -lt 0) {
        Add-CheckError 'ERROR line=0 l10n table markers L10N TABLE BEGIN/END not found'
        return
    }

    $rowPattern = '^\s*X\(\s*(?<enum>[A-Za-z_][A-Za-z0-9_]*)\s*,\s*L"(?<key>[^"\\]*)"\s*,\s*L"(?<en>(?:[^"\\]|\\.)*)"\s*,\s*L"(?<zh>(?:[^"\\]|\\.)*)"\s*\)\s*\\?\s*$'
    $keyPattern = '^[a-z0-9_]+(\.[a-z0-9_]+)+$'
    # 必须原样保留的格式占位符、按键、产品名与命令/前缀。
    $tokenPattern = '%[A-Za-z]|Ctrl(?:\+[A-Za-z]+)+|\b(?:Windows|Everything|Enter|Esc|Tab|Shift|Alt|Ctrl|F1|F2|F4|Windhawk|Google|Bing|DuckDuckGo|YouTube|Wikipedia|Chrome|Edge)\b|\b(?:find|bm|win|clip|recent|g):'

    $entries = New-Object System.Collections.ArrayList
    $keyMap = @{}
    $enumMap = @{}
    for ($i = $tblStart + 1; $i -lt $tblEnd; $i++) {
        $line = $SourceLines[$i]
        $lineNo = $i + 1
        if ($line.Trim().Length -eq 0) { continue }
        if ($line -match '^\s*#define\s+L10N_TEXT_TABLE\b') { continue }
        if ($line.TrimStart().StartsWith('//')) { continue }
        if ($line -match $rowPattern) {
            $entry = [pscustomobject]@{
                Enum = $Matches['enum']
                Key  = $Matches['key']
                En   = $Matches['en']
                Zh   = $Matches['zh']
                Line = $lineNo
            }
            [void]$entries.Add($entry)
        }
        elseif ($line.TrimStart().StartsWith('X(')) {
            Add-CheckError ("ERROR line={0} l10n malformed table row (expected X(Name, L'key', L'en', L'zh'))" -f $lineNo)
        }
        else {
            Add-CheckError ("ERROR line={0} l10n unexpected line inside L10N TABLE markers" -f $lineNo)
        }
    }
    if ($entries.Count -eq 0) {
        Add-CheckError 'ERROR line=0 l10n table has no entries'
        return
    }

    $uniqueKeys = 0
    $enOkCount = 0
    $zhOkCount = 0
    $placeholderOkCount = 0
    $tokenOkCount = 0
    foreach ($e in $entries) {
        # 每个词条执行 5 项检查：稳定键、英文列、中文列、格式占位符、保护记号。
        $script:extraCheckCount += 5

        if (-not ($e.Key -match $keyPattern)) {
            Add-CheckError ("ERROR line={0} l10n key '{1}' has invalid format" -f $e.Line, $e.Key)
        }
        if ($keyMap.ContainsKey($e.Key)) {
            Add-CheckError ("ERROR line={0} l10n duplicate key '{1}' (first at line {2})" -f $e.Line, $e.Key, $keyMap[$e.Key])
        }
        else {
            $keyMap[$e.Key] = $e.Line
            $uniqueKeys++
        }
        if ($enumMap.ContainsKey($e.Enum)) {
            Add-CheckError ("ERROR line={0} l10n duplicate enum name '{1}'" -f $e.Line, $e.Enum)
        }
        else {
            $enumMap[$e.Enum] = $e.Line
        }

        # 英文列：非空、不含中文（防止把中文误填进英文列或整体翻译掉）。
        if ([string]::IsNullOrWhiteSpace($e.En)) {
            Add-CheckError ("ERROR line={0} l10n key={1} has empty English text" -f $e.Line, $e.Key)
        }
        elseif (Test-HasCjk $e.En) {
            Add-CheckError ("ERROR line={0} l10n key={1} English text contains Chinese characters" -f $e.Line, $e.Key)
        }
        else {
            $enOkCount++
        }

        # 中文列：非空、确实包含中文字符。
        if ([string]::IsNullOrWhiteSpace($e.Zh)) {
            Add-CheckError ("ERROR line={0} l10n key={1} has empty zh-CN text" -f $e.Line, $e.Key)
        }
        elseif (-not (Test-HasCjk $e.Zh)) {
            Add-CheckError ("ERROR line={0} l10n key={1} zh-CN text contains no Chinese characters" -f $e.Line, $e.Key)
        }
        else {
            $zhOkCount++
        }

        # 格式占位符（%s / %d 等）：数量和顺序必须与英文列完全一致。
        $enPh = @([regex]::Matches($e.En, '%[A-Za-z]') | ForEach-Object { $_.Value })
        $zhPh = @([regex]::Matches($e.Zh, '%[A-Za-z]') | ForEach-Object { $_.Value })
        if (($enPh -join ',') -cne ($zhPh -join ',')) {
            Add-CheckError ("ERROR line={0} l10n key={1} format placeholders mismatch en=[{2}] zh=[{3}]" -f $e.Line, $e.Key, ($enPh -join ','), ($zhPh -join ','))
        }
        else {
            $placeholderOkCount++
        }

        # 按键、产品名、命令/前缀等保护记号：中文列不得漏掉、改写或调换顺序。
        # 唯一例外：模式胶囊的 main.activator.windows 指“打开的窗口”模式，按术语表约定译成“窗口”。
        $enTokens = @([regex]::Matches($e.En, $tokenPattern) | ForEach-Object { $_.Value })
        $zhTokens = @([regex]::Matches($e.Zh, $tokenPattern) | ForEach-Object { $_.Value })
        if ($e.Key -ceq 'main.activator.windows') {
            $enTokens = @($enTokens | Where-Object { $_ -cne 'Windows' })
            $zhTokens = @($zhTokens | Where-Object { $_ -cne 'Windows' })
        }
        # 任务 07D 例外：这里的 Enter 是句首动词“进入”（术语表 7.6 译作“进入或退出文件浏览器”），
        # 不是按键名，所以不按必须保留的按键记号检查。
        if ($e.Key -ceq 'help.files.enter_or_leave') {
            $enTokens = @($enTokens | Where-Object { $_ -cne 'Enter' })
            $zhTokens = @($zhTokens | Where-Object { $_ -cne 'Enter' })
        }
        if (($enTokens -join '|') -cne ($zhTokens -join '|')) {
            Add-CheckError ("ERROR line={0} l10n key={1} protected tokens mismatch en=[{2}] zh=[{3}]" -f $e.Line, $e.Key, ($enTokens -join '|'), ($zhTokens -join '|'))
        }
        else {
            $tokenOkCount++
        }
    }

    # ----- 任务 07D：面板 / F1 帮助页词条覆盖与“命令、前缀、按键、公式保持原文”检查 -----
    $entryByEnum = @{}
    foreach ($e in $entries) { $entryByEnum[$e.Enum] = $e }

    # 1) 面板与帮助页辅助词条（标签页、分区标题、占位符、页脚、文件浏览器关闭提示等）
    #    必须同时满足：在词条表里存在 + 被启动器生产代码通过 L10n::Text::枚举名 引用。
    $requiredPanelEnums = @(
        'PanelActions', 'PanelInformation', 'PanelDesktopApp', 'PanelStoreApp',
        'PanelPinToTop', 'PanelUnpinFromTop', 'PanelRunAsAdmin', 'PanelOpenFileLocation',
        'PanelCopyPath', 'PanelProperties', 'PanelRemoveFromRecents',
        'PanelWinClose', 'PanelWinMaxRestore', 'PanelWinAlwaysOnTop',
        'PanelWinMoveNextMonitor', 'PanelWinMovePrevMonitor',
        'InfoVersion', 'InfoCompany', 'InfoArchitecture', 'InfoPath', 'InfoSize',
        'InfoModified', 'InfoUses', 'InfoLastUsed', 'InfoNever',
        'InfoProcess', 'InfoState',
        'WinStateMinimized', 'WinStateMaximized', 'WinStateNormal', 'WinStateOnTopSuffix'
    )
    $requiredHelpAuxEnums = @(
        'HelpTabShortcuts', 'HelpTabCalculator',
        'HelpSecGettingAround', 'HelpSecActions', 'HelpSecPrefixes', 'HelpSecWindows',
        'HelpSecClipboard', 'HelpSecCalculator', 'HelpSecFiles', 'HelpSecFilters',
        'HelpSecOperators', 'HelpSecConstants', 'HelpSecFunctions', 'HelpSecNumbersUnits', 'HelpSecExample',
        'HelpNavOpenClose', 'HelpNavMoveResults', 'HelpNavOpenSelected', 'HelpNavCloseDetails',
        'HelpActActionsDetails', 'HelpActPinUnpinApp', 'HelpActRebuildIndex',
        'HelpPlaceholderShortcuts', 'HelpPlaceholderCalculator',
        'HelpFooterScroll', 'HelpFileBrowserOff'
    )
    $panelPresent = 0
    $panelReferenced = 0
    foreach ($n in $requiredPanelEnums) {
        $script:extraCheckCount += 2
        if ($entryByEnum.ContainsKey($n)) { $panelPresent++ }
        else { Add-CheckError ("ERROR line=0 l10n panel/help entry missing from table: {0}" -f $n) }
        if ($Text -cmatch ("L10n::Text::" + $n + "\b")) { $panelReferenced++ }
        else { Add-CheckError ("ERROR line=0 l10n entry not referenced by launcher code: {0}" -f $n) }
    }
    $helpAuxPresent = 0
    $helpAuxReferenced = 0
    foreach ($n in $requiredHelpAuxEnums) {
        $script:extraCheckCount += 2
        if ($entryByEnum.ContainsKey($n)) { $helpAuxPresent++ }
        else { Add-CheckError ("ERROR line=0 l10n help entry missing from table: {0}" -f $n) }
        if ($Text -cmatch ("L10n::Text::" + $n + "\b")) { $helpAuxReferenced++ }
        else { Add-CheckError ("ERROR line=0 l10n entry not referenced by launcher code: {0}" -f $n) }
    }

    # 2) F1 帮助页数据块（// >>> HELP TEXT BEGIN / <<< HELP TEXT END）：
    #    逐行核对每个 HelpRow 的左侧键列原文、说明列英文与词条对应、行数与顺序。
    $helpBegin = -1
    $helpEnd = -1
    for ($i = 0; $i -lt $SourceLines.Count; $i++) {
        if ($SourceLines[$i] -match '^\s*//\s*>>>\s*HELP TEXT BEGIN\s*$') { $helpBegin = $i; continue }
        if ($helpBegin -ge 0 -and $SourceLines[$i] -match '^\s*//\s*<<<\s*HELP TEXT END\s*$') { $helpEnd = $i; break }
    }
    $helpRowCount = 0
    $keyedRowCount = 0
    $literalRowCount = 0
    $keyColumnOk = 0
    $keyColumnTotal = 0
    $expectedHelpArrays = [ordered]@{
        kHelpPrefixRows = @('? g: b: d: y: w:', 'bm: clip:', 'recent: find:', 'win: >', 'Open Windows, Bookmarks…')
        kHelpClipRows = @('Enter / Ctrl + Enter', 'Ctrl + D', 'Ctrl + Shift + R')
        kHelpWindowRows = @('Ctrl + W', 'Ctrl + M', 'Ctrl + Shift + M', 'Ctrl + Shift + T', 'Ctrl + Shift + ← / →', 'Ctrl + Enter', 'Ctrl + Shift + C')
        kHelpCalcRows = @('12*8, 15%', 'Enter')
        kHelpFileRows = @('Tab', 'Enter / →', 'Backspace', 'Alt + ← / →', 'Ctrl + 1…9', 'Ctrl + Tab', 'Ctrl + L / Alt + D', 'Ctrl + Q', 'Ctrl + G', 'Ctrl + S', 'F2', 'Ctrl + Shift + N', 'Ctrl + T', 'Ctrl + Shift + C')
        kHelpFilterRows = @('*.pdf', 'type:image', 'dir: / file:', 'size:>10mb', 'modified:today')
        kCalcOpRows = @('+ - * /', '^', '%', '100 + 15%', '! or fact(x)', 'mod', 'of', '( )')
        kCalcConstRows = @('pi, e, tau', 'phi', 'ans')
        kCalcFnRows = @('sqrt cbrt', 'abs sign', 'round floor ceil trunc', 'sin cos tan', 'asin acos atan', 'sinh cosh tanh', 'log ln log2 exp')
        kCalcUnitRows = @('10 km to mi', '100 f to c', '255 to hex', '0xFF 0b1010 0o17')
        kCalcExampleRows = @('100 - 15%')
    }
    $expectedLiteralRows = @('pi, e, tau|3.14159, 2.71828, 6.28318', '100 - 15%|= 85')
    if ($helpBegin -lt 0 -or $helpEnd -lt 0) {
        Add-CheckError 'ERROR line=0 l10n help markers HELP TEXT BEGIN/END not found'
    }
    else {
        $helpRowPattern = '^\s*\{\s*L"(?<key>(?:[^"\\]|\\.)*)"\s*,\s*L"(?<desc>(?:[^"\\]|\\.)*)"(?:\s*,\s*L10n::Text::(?<enum>[A-Za-z0-9_]+))?\s*\}\s*,?\s*$'
        $rowsByArray = @{}
        $literalRows = New-Object System.Collections.ArrayList
        $curArray = ''
        for ($i = $helpBegin + 1; $i -lt $helpEnd; $i++) {
            $line = $SourceLines[$i]
            $lineNo = $i + 1
            if ($line -match 'static const HelpRow\s+(?<name>[A-Za-z0-9_]+)\[\]\s*=\s*\{') {
                $curArray = $Matches['name']
                if (-not $rowsByArray.ContainsKey($curArray)) { $rowsByArray[$curArray] = New-Object System.Collections.ArrayList }
                continue
            }
            if ($curArray -ne '' -and $line -match '^\s*\};') { $curArray = ''; continue }
            if ($curArray -eq '' -or $line.Trim().Length -eq 0) { continue }
            if ($line.TrimStart().StartsWith('//')) { continue }
            if ($line -match $helpRowPattern) {
                $helpRowCount++
                $script:extraCheckCount++
                $rowKey = $Matches['key']
                $rowDesc = $Matches['desc']
                $rowEnum = [string]$Matches['enum']
                [void]$rowsByArray[$curArray].Add($rowKey)
                if ($rowEnum -ne '') {
                    $keyedRowCount++
                    if (-not $entryByEnum.ContainsKey($rowEnum)) {
                        Add-CheckError ("ERROR line={0} l10n help row uses enum missing from table: {1}" -f $lineNo, $rowEnum)
                    }
                    elseif ($entryByEnum[$rowEnum].En -cne $rowDesc) {
                        Add-CheckError ("ERROR line={0} l10n help row enum={1} English text differs from table en column" -f $lineNo, $rowEnum)
                    }
                }
                else {
                    $literalRowCount++
                    [void]$literalRows.Add($rowKey + '|' + $rowDesc)
                }
            }
            elseif ($line -match '^\s*\{\s*L"') {
                Add-CheckError ("ERROR line={0} l10n malformed help row (expected key, English desc and optional L10n::Text key)" -f $lineNo)
            }
        }

        # 逐个数组核对左侧键列原文未被翻译/改写，行数与顺序完全一致
        foreach ($arrName in $expectedHelpArrays.Keys) {
            $expectedKeys = @($expectedHelpArrays[$arrName])
            $actualKeys = @()
            if ($rowsByArray.ContainsKey($arrName)) { $actualKeys = @($rowsByArray[$arrName]) }
            if ($actualKeys.Count -ne $expectedKeys.Count) {
                Add-CheckError ("ERROR line=0 l10n help array {0} row count changed: expected={1} actual={2}" -f $arrName, $expectedKeys.Count, $actualKeys.Count)
            }
            for ($k = 0; $k -lt $expectedKeys.Count; $k++) {
                $keyColumnTotal++
                $script:extraCheckCount++
                if ($k -lt $actualKeys.Count -and $actualKeys[$k] -ceq $expectedKeys[$k]) {
                    $keyColumnOk++
                }
                else {
                    Add-CheckError ("ERROR line=0 l10n help array {0} key column changed at row {1}" -f $arrName, ($k + 1))
                }
            }
        }
        # 纯数字/公式示例行：只允许这两行没有词条，内容必须原样
        $literalJoined = @($literalRows) -join ' ; '
        $expectedLiteralJoined = $expectedLiteralRows -join ' ; '
        if ($literalJoined -cne $expectedLiteralJoined) {
            Add-CheckError 'ERROR line=0 l10n help literal rows changed (expected only the numeric/formula example rows)'
        }
    }

    # 3) 计算器公式、筛选示例、前缀等在中文列中必须原样保留
    $preservedSnippets = [ordered]@{
        'help.sec.windows' = @('win:')
        'help.files.switch_drive' = @('C:', 'D:', '…')
        'help.filters.size' = @('1mb..10mb')
        'help.filters.modified' = @('2026-01-31')
        'help.calc.operator_power' = @('2^10 = 1024')
        'help.calc.operator_percent' = @('15% = 0.15')
        'help.calc.operator_factorial' = @('5! = 120')
        'help.calc.operator_mod' = @('10 mod 3 = 1')
        'help.calc.operator_of' = @('20% = 30')
        'help.calc.operator_group' = @('(2+3)*4 = 20')
        'help.calc.constant_golden' = @('1.61803')
        'help.calc.function_abs_sign' = @('-1 / 0 / 1')
    }
    $snippetTotal = 0
    $snippetOk = 0
    foreach ($keyName in $preservedSnippets.Keys) {
        foreach ($snip in @($preservedSnippets[$keyName])) {
            $snippetTotal++
            $script:extraCheckCount++
            $found = $false
            if ($keyMap.ContainsKey($keyName)) {
                foreach ($e in $entries) {
                    if ($e.Key -ceq $keyName -and $e.Zh.Contains($snip)) { $found = $true; break }
                }
            }
            if ($found) { $snippetOk++ }
            else { Add-CheckError ("ERROR line=0 l10n key={0} zh-CN text lost preserved literal: {1}" -f $keyName, $snip) }
        }
    }

    [void]$detailLines.Add(("L10N_HELP rows={0} keyed_rows={1} literal_rows={2} key_columns_ok={3}/{4} aux_enums_present={5}/{6} aux_enums_referenced={7}/{6} preserved_snippets={8}/{9}" -f `
        $helpRowCount, $keyedRowCount, $literalRowCount, $keyColumnOk, $keyColumnTotal, $helpAuxPresent, $requiredHelpAuxEnums.Count, $helpAuxReferenced, $snippetOk, $snippetTotal))
    [void]$detailLines.Add(("L10N_PANEL enums_present={0}/{1} enums_referenced={2}/{1}" -f `
        $panelPresent, $requiredPanelEnums.Count, $panelReferenced))

    [void]$detailLines.Add(("L10N_TABLE entries={0} unique_keys={1} english_ok={2} zh_cjk_ok={3} placeholders_ok={4} protected_tokens_ok={5}" -f `
        $entries.Count, $uniqueKeys, $enOkCount, $zhOkCount, $placeholderOkCount, $tokenOkCount))
}

Invoke-LauncherTextChecks -Text $sourceText -SourceLines $lines

# ---------------------------------------------------------------------------
# 五、输出结果：全部为 ASCII；报告文件以 UTF-8 无 BOM 写入
# ---------------------------------------------------------------------------
$out = New-Object System.Collections.ArrayList

if ($script:errors.Count -gt 0) {
    foreach ($err in $script:errors) { [void]$out.Add($err) }
}

foreach ($dl in $detailLines) { [void]$out.Add($dl) }

[void]$out.Add(("METADATA name_zh={0} description_zh_chars={1}" -f `
    $(if ($zhMeta.ContainsKey('name') -and $zhMeta['name'].Count -gt 0) { $zhMeta['name'][0].Value } else { '<missing>' }), `
    $(if ($zhMeta.ContainsKey('description') -and $zhMeta['description'].Count -gt 0) { $zhMeta['description'][0].Value.Length } else { 0 })))

if ($script:errors.Count -gt 0) {
    [void]$out.Add(("LOCALIZATION_SETTINGS_FAILED errors={0} groups={1} settings={2} descriptions={3} option_sets={4} options={5} extra_checks={6}" -f `
        $script:errors.Count, $stats.Groups, $stats.Settings, $stats.Descriptions, $stats.OptionSets, $stats.OptionsEn, $script:extraCheckCount))
}
else {
    [void]$out.Add(("LOCALIZATION_SETTINGS_OK groups={0} group_names_zh={1} settings={2} setting_names_zh={3} descriptions={4} descriptions_zh={5} option_sets={6} option_sets_zh={7} options={8} options_zh={9} metadata_name_zh={10} metadata_description_zh={11} extra_checks={12} errors=0" -f `
        $stats.Groups, $stats.GroupNamesZh, $stats.Settings, $stats.SettingNamesZh, $stats.Descriptions, $stats.DescriptionsZh, $stats.OptionSets, $stats.OptionSetsZh, $stats.OptionsEn, $stats.OptionsZh, $nameZhCount, $descZhCount, $script:extraCheckCount))
}

$outputText = ($out -join "`r`n") + "`r`n"

if (-not [string]::IsNullOrWhiteSpace($ReportPath)) {
    if (-not [System.IO.Path]::IsPathRooted($ReportPath)) {
        $ReportPath = Join-Path (Get-Location).Path $ReportPath
    }
    $ReportPath = [System.IO.Path]::GetFullPath($ReportPath)
    $reportDir = Split-Path -Parent $ReportPath
    if (-not (Test-Path -LiteralPath $reportDir)) {
        [void](New-Item -ItemType Directory -Path $reportDir -Force)
    }
    $utf8NoBom = New-Object System.Text.UTF8Encoding($false)
    [System.IO.File]::WriteAllText($ReportPath, $outputText, $utf8NoBom)
}

foreach ($line in $out) { Write-Output $line }

if ($script:errors.Count -gt 0) { exit 1 }
exit 0
