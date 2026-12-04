$ErrorActionPreference = 'Stop'

$so = "C:\Users\User\Downloads\libminecraftpe.so"
$targets = @('11LocalPlayer', '19LevelRendererPlayer', '6Player', '16MovePlayerPacket', '6Camera')

$bytes = [System.IO.File]::ReadAllBytes($so)
$enc = [System.Text.Encoding]::GetEncoding(28591)

function IsIdent([byte]$c) {
    return (($c -ge 0x30 -and $c -le 0x39) -or ($c -ge 0x41 -and $c -le 0x5A) -or ($c -ge 0x61 -and $c -le 0x7A) -or $c -eq 0x5F)
}

# ---------- 1) 精确匹配 RTTI 名字 ----------
$nameAddrs = @{}
foreach ($t in $targets) {
    $tb = $enc.GetBytes($t)
    $list = New-Object System.Collections.Generic.List[long]
    $pos = 0
    while ($true) {
        $idx = [Array]::IndexOf($bytes, $tb[0], $pos)
        if ($idx -lt 0 -or $idx + $tb.Length -ge $bytes.Length) { break }
        $ok = $true
        for ($k = 0; $k -lt $tb.Length; $k++) {
            if ($bytes[$idx + $k] -ne $tb[$k]) { $ok = $false; break }
        }
        if ($ok) {
            $after = $bytes[$idx + $tb.Length]
            $before = if ($idx -gt 0) { $bytes[$idx - 1] } else { [byte]0 }
            if ($after -eq 0 -and -not (IsIdent $before)) { $list.Add([long]$idx) }
        }
        $pos = $idx + 1
    }
    $nameAddrs[$t] = $list
    "== {0}: {1}" -f $t, (($list | ForEach-Object { '0x{0:x}' -f $_ }) -join ', ')
}

# ---------- 2) section ----------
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

# ---------- 3) 扫重定位：找指向 RTTI 名字的数据槽 ----------
$want = @{}
foreach ($t in $targets) { foreach ($a in $nameAddrs[$t]) { $want[[long]$a] = $t } }
"want-name-addresses: $($want.Count)"

$rela = $secs | Where-Object { $_.type -eq 4 -and $_.size -gt 1000000 } | Select-Object -First 1
$cnt = [int]($rela.size / 24)
"scanning $cnt relocations (section @0x{0:x}) ..." -f $rela.off

$hits = New-Object System.Collections.Generic.List[object]
$baseOff = [int]$rela.off
for ($i = 0; $i -lt $cnt; $i++) {
    $o = $baseOff + $i * 24
    $addend = [BitConverter]::ToInt64($bytes, $o + 16)
    if ($addend -gt 0 -and $want.ContainsKey($addend)) {
        $roff = [BitConverter]::ToUInt64($bytes, $o)
        $hits.Add([pscustomobject]@{ target = $want[$addend]; nameAddr = [long]$addend; slot = [long]$roff })
    }
}

"--- typeinfo candidates ---"
foreach ($h in $hits) {
    "{0,-24} name@0x{1:x}  typeinfo@0x{2:x}  (name-slot 0x{1:x})" -f $h.target, $h.nameAddr, ($h.slot - 8)
}
