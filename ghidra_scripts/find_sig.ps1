$ErrorActionPreference = 'Stop'

# 在 libminecraftpe.so 里按「通配字节串」搜索（? = 任意字节）
function Find-Pattern {
    param(
        [string]$File,
        [string]$Pattern,
        [int]$MaxHits = 5
    )

    $tokens = $Pattern.Trim() -split '\s+'
    $bytes = New-Object int[] $tokens.Count
    for ($i = 0; $i -lt $tokens.Count; $i++) {
        $t = $tokens[$i]
        if ($t -eq '?' -or $t -eq '??') { $bytes[$i] = -1 } else { $bytes[$i] = [Convert]::ToInt32($t, 16) }
    }

    # 最长连续具体字节段作为锚点
    $bestStart = 0; $bestLen = 0; $curStart = 0; $curLen = 0
    for ($i = 0; $i -lt $bytes.Length; $i++) {
        if ($bytes[$i] -ge 0) {
            if ($curLen -eq 0) { $curStart = $i }
            $curLen++
            if ($curLen -gt $bestLen) { $bestLen = $curLen; $bestStart = $curStart }
        } else { $curLen = 0 }
    }

    $anchor = New-Object byte[] $bestLen
    for ($i = 0; $i -lt $bestLen; $i++) { $anchor[$i] = [byte]$bytes[$bestStart + $i] }
    $enc = [System.Text.Encoding]::GetEncoding(28591)
    $anchorStr = $enc.GetString($anchor)

    $hits = New-Object System.Collections.Generic.List[long]
    $chunkSize = 32MB
    $overlap = 4096
    $fs = [System.IO.File]::OpenRead($File)
    try {
        $buf = New-Object byte[] ($chunkSize + $overlap)
        $base = [long]0
        while ($true) {
            $fs.Position = $base
            $read = 0
            while ($read -lt $buf.Length) {
                $n = $fs.Read($buf, $read, $buf.Length - $read)
                if ($n -le 0) { break }
                $read += $n
            }
            if ($read -eq 0) { break }
            $text = $enc.GetString($buf, 0, $read)
            $idx = 0
            while ($true) {
                $idx = $text.IndexOf($anchorStr, $idx, [StringComparison]::Ordinal)
                if ($idx -lt 0) { break }
                $pos = $idx - $bestStart
                if ($pos -ge 0 -and $pos + $bytes.Length -le $read) {
                    $ok = $true
                    for ($k = 0; $k -lt $bytes.Length; $k++) {
                        if ($bytes[$k] -ge 0 -and $buf[$pos + $k] -ne $bytes[$k]) { $ok = $false; break }
                    }
                    if ($ok) {
                        $hits.Add($base + $pos)
                        if ($hits.Count -ge $MaxHits) { return $hits }
                    }
                }
                $idx += 1
            }
            if ($read -lt $buf.Length) { break }
            $base += ($read - $overlap)
        }
    }
    finally { $fs.Dispose() }
    return $hits
}

$so = "C:\Users\User\Downloads\libminecraftpe.so"

$patterns = @(
    @{ name = 'LevelRendererPlayer::getFov'; pat = '? ? ? FC ? ? ? 6D ? ? ? A9 ? ? ? F9 ? ? ? A9 ? ? ? 91 08 40 20 1E F4 03 01 2A' },
    @{ name = 'LocalPlayer::applyTurnDelta'; pat = '? ? ? D1 ? ? ? FD ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 56 D0 3B D5 F3 03 00 AA F4 03 01 AA ? ? ? F9 ? ? ? F8 ? ? ? F9 ? ? ? F9' }
)

foreach ($p in $patterns) {
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $r = Find-Pattern -File $so -Pattern $p.pat -MaxHits 5
    $sw.Stop()
    $hitText = if ($r.Count -eq 0) { 'NO MATCH' } else { ($r | ForEach-Object { '0x{0:x}' -f $_ }) -join ', ' }
    "{0,-32} hits={1}  [{2}]  {3:N1}s" -f $p.name, $r.Count, $hitText, $sw.Elapsed.TotalSeconds
}
