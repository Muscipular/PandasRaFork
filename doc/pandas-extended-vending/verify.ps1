# 只读检查协议和升级脚本，适用于 PowerShell 7。无需连接数据库。
$ErrorActionPreference = 'Stop'
$root = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
function Read-VendingSource([string]$path) {
    [System.IO.File]::ReadAllText((Join-Path $root $path), [System.Text.UTF8Encoding]::new($false, $true)).Replace("`r`n", "`n")
}

$headers = Read-VendingSource 'src/map/packets_struct.hpp'
$packetDb = Read-VendingSource 'src/map/clif_packetdb.hpp'
$layout = [ordered]@{
    ZC_VEND_CURRENCY    = '2008 30 16packetType 16packetLength 32ownerAid 32storeId 32currencyId 32iconItemId 64balance 8type 8context'
    ZC_VEND_CATALOG     = '2009 31 16packetType 16packetLength 16version 32revision 16count 16taxRate 32taxMin 8overMax 32maxPrice 32maxZeny 32maxCash'
    ZC_VEND_CATALOG_ENTRY = '- 14 32currencyId 8type 32itemId 32iconItemId 8nameLen'
    ZC_VEND_CHOICES     = '200a 16 16packetType 16packetLength 32revision 32requestId 16timeoutSec 16count'
    ZC_VEND_CHOICE      = '- 12 32currencyId 64balance'
    ZC_VEND_RESULT      = '200b 9 16packetType 16packetLength 32requestId 8result'
    CZ_VEND_CATALOG_ACK = '0cf0 8 16packetType 16version 32revision'
    CZ_VEND_SELECT      = '0cf1 14 16packetType 32revision 32requestId 32currencyId'
}
foreach ($key in $layout.Keys) {
    $id, $length, $fields = $layout[$key].Split(' ')
    $body = [regex]::Match($headers, "struct PACKET_$key\s*\{([^}]+)\}\s*__attribute__\(\(packed\)\)").Groups[1].Value
    $bytes = 0
    $actual = foreach ($line in $body.Split(';')) {
        if (!$line.Trim()) { continue }
        if ($line.Trim() -notmatch '^uint(8|16|32|64)\s+(.+)$') { throw "无法解析 $key 的 $line" }
        $bits = [int]$Matches[1]
        foreach ($field in $Matches[2].Split(',')) {
            $bytes += $bits / 8
            "$bits$($field.Trim())"
        }
    }
    if ($bytes -ne [int]$length -or ($actual -join ' ') -cne ($fields -join ' ')) {
        throw "$key 的字段或长度与 V2 不一致"
    }
    if ($id -eq '-') { continue }
    if ($headers -notmatch "DEFINE_PACKET_HEADER\($key,\s*0x$id\)" -or
        [regex]::Matches($headers, "(?i)DEFINE_PACKET_HEADER\(\w+,\s*0x$id\)").Count -ne 1) {
        throw "$key 的包号缺失或重复"
    }
    if ($key.StartsWith('CZ_') -and $packetDb -notmatch "parseable_packet\(\s*HEADER_$key,\s*sizeof\(\s*PACKET_$key\s*\)") {
        throw "$key 未登记为定长上行包"
    }
    Write-Output "$key 0x$id 包头 $bytes 字节"
}

# 只读取现代封包的首个结构声明。以字节为单位核对打开与关闭宏时的字段偏移。
function Measure-VendingPacket([string]$name, [bool]$enabled) {
    $body = [regex]::Match($headers, "struct PACKET_$name\s*\{([^}]+)\}\s*__attribute__\(\(packed\)\)").Groups[1].Value
    if (!$body) { throw "找不到 $name" }
    $branch = if ($enabled) { '$1' } else { '' }
    $body = $body -replace '(?s)#ifdef Pandas_Extended_Vending\n(.*?)#endif', $branch
    $body = $body -replace '(?s)#if PACKETVER_MAIN_NUM >= 20181121[^\n]+\n(.*?)#else.*?#endif', '$1'
    $width = @{ char = 1; uint8 = 1; int16 = 2; uint16 = 2; uint32 = 4; uint64 = 8; EQUIPSLOTINFO = 16; ItemOptions = 5 }
    $count = @{ MESSAGE_SIZE = 80; MAX_ITEM_OPTIONS = 5 }
    $size = 0
    $extension = @()
    foreach ($line in $body.Split(';')) {
        if (!$line.Trim()) { continue }
        if ($line.Trim() -match '^struct PACKET_\w+_sub items\[\]$') { continue }
        if ($line.Trim() -notmatch '^(?:struct )?(\w+)\s+(\w+)(?:\[(\w+)\])?$') { throw "$name 无法解析 $line" }
        $type, $field, $array = $Matches[1], $Matches[2], $Matches[3]
        if (!$width[$type] -or ($array -and !$count[$array])) { throw "$name 未知字段 $line" }
        if ($field -in 'currencyId', 'balance', 'storeId' -and !($name -like '*SEARCH*' -and $field -eq 'storeId')) {
            $extension += "$field@$size"
        }
        $size += $width[$type] * $(if ($array) { $count[$array] } else { 1 })
    }
    "$size $extension".Trim()
}
$modern = @{
    ZC_STORE_ENTRY = '86', '94 storeId@86 currencyId@90'
    ZC_PC_PURCHASE_ITEMLIST_FROMMC = '12', '24 currencyId@12 balance@16'
    ZC_PC_PURCHASE_ITEMLIST_FROMMC_sub = '64', '64'
    ZC_PC_PURCHASE_MYITEMLIST = '8', '24 currencyId@8 storeId@12 balance@16'
    ZC_PC_PURCHASE_MYITEMLIST_sub = '58', '58'
    ZC_SEARCH_STORE_INFO_ACK = '7', '7'
    ZC_SEARCH_STORE_INFO_ACK_sub = '142', '146 currencyId@142'
}
foreach ($key in $modern.Keys) {
    foreach ($mode in 0, 1) {
        $actual = Measure-VendingPacket $key ([bool]$mode)
        if ($actual -cne $modern[$key][$mode]) { throw "$key 模式 $mode 布局不符，实际为 $actual" }
    }
    Write-Output "$key 原生与 V2 布局一致性检查通过"
}
$session = Read-VendingSource 'src/map/vending_session.cpp'
$clif = Read-VendingSource 'src/map/clif.cpp'
if ($session -notmatch 'catalog_version\s*=\s*2;' -or
    (Read-VendingSource 'src/map/vending.hpp') -notmatch 'e_vend_context\s*:\s*uint8\s*\{\s*prepare = 3, own = 4, refresh = 6\s*\}' -or
    $clif -match 'vending_(search_)?context\(' -or $clif -notmatch 'SEARCHTYPE_VENDING \? ssitem->currency_id : 0' -or
    (Read-VendingSource 'src/map/battle.cpp') -match '"extended_vending"' -or
    (Read-VendingSource 'conf/battle/pandas.conf') -match '(?m)^\s*extended_vending\s*:') {
    throw '协议版本、币种通知、采购补零或编译开关不符'
}
$specs = foreach ($doc in 'SPEC.md', 'Caravan-SPEC.md') {
    [regex]::Match((Read-VendingSource "doc/pandas-extended-vending/$doc"), '(?s)## 双端协议 V2\n.*?(?=\n## )').Value
}
if (!$specs[0] -or $specs[0] -cne $specs[1]) { throw '双端协议文档不一致' }
Write-Output 'V2 版本、通知场景、采购补零、开关与双端协议文档检查通过。'

$upgrades = foreach ($path in 'sql-files/upgrades/upgrade_20261219.sql', 'sql-files/composer/community/main/upgrade_to_1.2.5.1_main.sql') {
    $sql = Read-VendingSource $path
    $pos = $sql.IndexOf('CREATE PROCEDURE UPDATE_PANDAS_VENDING()')
    if ($pos -lt 0) { throw "$path 未找到露店升级过程" }
    $sql.Substring($pos).Trim()
}
if ($upgrades[0] -cne $upgrades[1]) { throw '两条升级路径的露店迁移过程不一致' }
$schema = [regex]::Match((Read-VendingSource 'sql-files/main.sql'), 'CREATE TABLE IF NOT EXISTS `vendings` \(([^;]+)').Value
foreach ($column in 'currency_id', 'currency_type', 'currency_item_id') {
    $type = if ($column -eq 'currency_type') { 'tinyint' } else { 'int' }
    $pattern = ('`{0}` {1}(\(\d+\))? unsigned NOT NULL DEFAULT ''?0''?' -f $column, $type)
    if ($schema -notmatch $pattern -or $upgrades[0] -notmatch $pattern) { throw "$column 定义不一致" }
}
Write-Output '新装表及两条升级路径的币种列一致。'
