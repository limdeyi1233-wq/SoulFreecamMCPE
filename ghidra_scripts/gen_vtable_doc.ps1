$ErrorActionPreference = 'Stop'

$w = "C:\Users\User\Documents\deepseek-harness\default-workspace"
$lines = Get-Content "$w\.tmp_bt\vtables.txt"
$out = New-Object System.Collections.Generic.List[string]

$out.Add("# 接口逆向（RTTI / vtable）")
$out.Add("")
$out.Add("目标：``libminecraftpe.so``（Bedrock 1.26.x arm64-v8a，MD5 ``91f59829…``）")
$out.Add("")
$out.Add("地址约定：**表中是文件 VA**；Ghidra 里要 **+0x100000**（镜像基址）。")
$out.Add("")
$out.Add("## 一、怎么得到的")
$out.Add("")
$out.Add("参考包 ``bedrock_toolbox_native 0.2.0`` 的 ``RuntimeProbe::verifyVtables`` 里硬编码了四条：")
$out.Add("")
$out.Add('```')
$out.Add('checkOneVtable(base, 0x11574998, "11LocalPlayer")')
$out.Add('checkOneVtable(base, 0x11803d50, "6Player")')
$out.Add('checkOneVtable(base, 0x11555b60, "19LevelRendererPlayer")')
$out.Add('checkOneVtable(base, 0x1169b898, "16MovePlayerPacket")')
$out.Add('```')
$out.Add("")
$out.Add("注意类名前缀是 ``11LocalPlayer`` / ``19LevelRendererPlayer``（不是 13/18）。")
$out.Add("顺着 RTTI 名字字符串，沿 ``.rela.dyn`` 的重定位 addend 反查：")
$out.Add("**name 字符串 → typeinfo 结构 → vtable**。")
$out.Add("")
$out.Add("## 二、typeinfo")
$out.Add("")
$out.Add("| 类 | typeinfo | name 字符串 |")
$out.Add("|---|---|---|")
$out.Add("| LocalPlayer | 0x139f8a30 | 0x2e3bc9b |")
$out.Add("| LevelRendererPlayer | 0x13a56e88 | 0x2ef59da |")
$out.Add("| MovePlayerPacket | 0x13b96b10 | 0x30bac4d |")
$out.Add("| Player | 0x13d45580 | 0x33ea164 |")
$out.Add("")
$out.Add("> ``Camera`` 没有独立 RTTI —— 它不是多态类，相机不走虚函数调用。")
$out.Add("")
$out.Add("## 三、vtable")
$out.Add("")

function Flush-Vtable {
    param($out, $name, $addr, $rows)
    if (-not $name) { return }
    $out.Add("### $name @ 0x$addr")
    $out.Add("")
    $out.Add("| slot | 函数地址 | Ghidra 地址 |")
    $out.Add("|---|---|---|")
    foreach ($r in $rows) {
        $gh = [int64]$r.addr + 0x100000
        $line = "| " + $r.slot + " | 0x" + ("{0:x}" -f $r.addr) + " | 0x" + ("{0:x}" -f $gh) + " |"
        $out.Add($line)
    }
    $out.Add("")
}

$cur = $null
$curAddr = $null
$rows = @()
foreach ($l in $lines) {
    if ($l -match '^===== (\S+)\s+vtable @ 0x([0-9a-f]+)') {
        Flush-Vtable $out $cur $curAddr $rows
        $cur = $matches[1]
        $curAddr = $matches[2]
        $rows = @()
    }
    elseif ($l -match '^\s+\[\s*(\d+)\]\s+0x([0-9a-f]+)') {
        $rows += [pscustomobject]@{ slot = [int]$matches[1]; addr = [Convert]::ToInt64($matches[2], 16) }
    }
}
Flush-Vtable $out $cur $curAddr $rows

$out.Add("## 四、怎么用")
$out.Add("")
$out.Add("- 想 hook 某个虚方法：直接对表里的函数地址做 detour，**不需要签名扫描**")
$out.Add("- 想看方法干什么：Ghidra 里跳 Ghidra 地址列，建函数后反编译")
$out.Add("- LocalPlayer 的方法集中在 ``0xaf5xxxx``；LevelRendererPlayer 集中在 ``0xb7xxxxx``")
$out.Add("  —— 和之前扫出来的 ``applyTurnDelta``(0xaf60400) / ``getFov``(0xb7c9244) 对得上")
$out.Add("")
$out.Add("> 每张表最多展开 64 项，超出的槽位没列。")

$doc = "$w\docs\接口逆向.md"
[System.IO.File]::WriteAllText($doc, ($out -join "`n"), (New-Object System.Text.UTF8Encoding($false)))
"written lines=$($out.Count)"
