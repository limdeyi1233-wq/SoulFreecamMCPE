$ErrorActionPreference = 'Stop'

$so = "C:\Users\User\Downloads\libminecraftpe.so"
$bytes = [System.IO.File]::ReadAllBytes($so)

$typeinfos = @{
    'LocalPlayer'         = [long]0x139f8a30
    'LevelRendererPlayer' = [long]0x13a56e88
    'MovePlayerPacket'    = [long]0x13b96b10
    'Player'              = [long]0x13d45580
}

$shoff = [BitConverter]::ToUInt64($bytes, 40)
$shentsize = [BitConverter]::ToUInt16($bytes, 58)
$shnum = [BitConverter]::ToUInt16($bytes, 60)
$secs = @()
for ($i = 0; $i -lt $shnum; $i++) {
    $o = [int]$shoff + $i * $shentsize
    $secs += [pscustomobject]@{
        type = [BitConverter]::ToUInt32($bytes, $o + 4)
        addr = [BitConverter]::ToUInt64($bytes, $o + 16)
        off  = [BitConverter]::ToUInt64($bytes, $o + 24)
        size = [BitConverter]::ToUInt64($bytes, $o + 32)
    }
}
$text = $secs | Where-Object { $_.addr -eq 0x6834d60 } | Select-Object -First 1
$textLo = [long]$text.addr
$textHi = [long]($text.addr + $text.size)

$rela = $secs | Where-Object { $_.type -eq 4 -and $_.size -gt 1000000 } | Select-Object -First 1
$cnt = [int]($rela.size / 24)
$baseOff = [int]$rela.off

$tiLookup = @{}
foreach ($k in $typeinfos.Keys) { $tiLookup[$typeinfos[$k]] = $k }

# ---- pass 1: 找引用 typeinfo 的槽 ----
$vtHits = New-Object System.Collections.Generic.List[object]
for ($i = 0; $i -lt $cnt; $i++) {
    $o = $baseOff + $i * 24
    $addend = [BitConverter]::ToInt64($bytes, $o + 16)
    if ($addend -le 0) { continue }
    if ($tiLookup.ContainsKey($addend)) {
        $roff = [BitConverter]::ToUInt64($bytes, $o)
        $vtHits.Add([pscustomobject]@{ cls = $tiLookup[$addend]; vstart = [long]$roff - 8 })
    }
}
"vtable candidates: $($vtHits.Count)"
foreach ($h in $vtHits) { "   {0,-22} vtable@0x{1:x}" -f $h.cls, $h.vstart }

# ---- 需要的槽集合 ----
$needed = New-Object 'System.Collections.Generic.HashSet[long]'
foreach ($h in $vtHits) {
    for ($k = 0; $k -lt 66; $k++) { [void]$needed.Add($h.vstart + $k * 8) }
}
"needed slots: $($needed.Count)"

# ---- pass 2: 取这些槽的 addend ----
$vals = @{}
for ($i = 0; $i -lt $cnt; $i++) {
    $o = $baseOff + $i * 24
    $roff = [BitConverter]::ToUInt64($bytes, $o)
    if ($needed.Contains([long]$roff)) {
        $vals[[long]$roff] = [BitConverter]::ToInt64($bytes, $o + 16)
    }
}
"solved slots: $($vals.Count)"

function Get-SlotValue([long]$addr) {
    if ($vals.ContainsKey($addr)) { return $vals[$addr] }
    $sec = $secs | Where-Object { $_.addr -le $addr -and $addr -lt ($_.addr + $_.size) } | Select-Object -First 1
    if (-not $sec) { return 0 }
    $fo = [int]$sec.off + ($addr - [long]$sec.addr)
    if ($fo + 8 -gt $bytes.Length) { return 0 }
    return [BitConverter]::ToInt64($bytes, $fo)
}

foreach ($h in $vtHits) {
    "`n===== {0}  vtable @ 0x{1:x} =====" -f $h.cls, $h.vstart
    "   offset-to-top = {0}" -f (Get-SlotValue $h.vstart)
    "   typeinfo      = 0x{0:x}" -f (Get-SlotValue ($h.vstart + 8))
    for ($k = 0; $k -lt 64; $k++) {
        $v = Get-SlotValue ($h.vstart + 16 + $k * 8)
        if ($v -eq 0) { break }
        $tag = if ($v -ge $textLo -and $v -lt $textHi) { 'code' } else { 'DATA?' }
        "   [{0,2}] 0x{1:x}   {2}" -f $k, $v, $tag
    }
}
