# Installs Mote on a real Windows desktop, inserts emoji with both shortcuts, then uninstalls it.
param([string]$Setup = 'MoteSetup.exe', [string]$Out = 'shots')
$ErrorActionPreference = 'Stop'
$Setup = (Resolve-Path $Setup).Path; New-Item -ItemType Directory -Force $Out | Out-Null; $Out = (Resolve-Path $Out).Path
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices; using System.Text;
public static class U {
  [DllImport("user32.dll")] public static extern void keybd_event(byte k, byte s, uint f, UIntPtr e);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, uint x, uint y, uint d, UIntPtr e);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string c, string t);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
}
'@
[U]::SetProcessDPIAware() | Out-Null
$script:bad = 0
function Check($name, $ok, $info = '') { if ($ok) { "PASS  $name" } else { "FAIL  $name  $info"; $script:bad++ } }
function Down($k) { [U]::keybd_event($k, 0, 0, [UIntPtr]::Zero) }
function Up($k) { [U]::keybd_event($k, 0, 2, [UIntPtr]::Zero) }
function Tap($k) { Down $k; Start-Sleep -Milliseconds 30; Up $k; Start-Sleep -Milliseconds 40 }
function Word($w) { foreach ($c in $w.ToUpper().ToCharArray()) { Tap ([byte][char]$c) } }
function Shot($n) { $b = [Windows.Forms.Screen]::PrimaryScreen.Bounds; $i = New-Object Drawing.Bitmap $b.Width, $b.Height; $g = [Drawing.Graphics]::FromImage($i); $g.CopyFromScreen(0, 0, 0, 0, $i.Size); $i.Save("$Out\$n.png"); $g.Dispose(); $i.Dispose() }
function Front { $s = New-Object Text.StringBuilder 64; [U]::GetClassName([U]::GetForegroundWindow(), $s, 64) | Out-Null; $s.ToString() }
function Popup { $h = [U]::FindWindow('MoteEmojiPicker', [NullString]::Value); $h -ne [IntPtr]::Zero -and [U]::IsWindowVisible($h) }

$exe = "$env:LOCALAPPDATA\Programs\Mote\Mote.exe"; $lnk = "$env:APPDATA\Microsoft\Windows\Start Menu\Programs\Mote.lnk"
$run = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'; $un = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\Mote'
function RunValue { (Get-ItemProperty $run -ErrorAction SilentlyContinue).Mote }

Set-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize' AppsUseLightTheme 0 -ErrorAction SilentlyContinue
$p = Start-Process $Setup '--install --quiet' -PassThru; Check 'installer finishes' ($p.WaitForExit(30000) -and $p.ExitCode -eq 0) "code $($p.ExitCode)"
Start-Sleep 3
Check 'program is in the user folder' (Test-Path $exe)
Check 'Start menu entry' ((Test-Path $lnk) -and (New-Object -ComObject WScript.Shell).CreateShortcut($lnk).TargetPath -eq $exe)
Check 'starts with Windows' ((RunValue) -like "*$exe*--background*") (RunValue)
Check 'listed in Windows Settings' ((Get-ItemProperty $un -ErrorAction SilentlyContinue).DisplayName -eq 'Mote')
Check 'running' ([bool](Get-Process Mote -ErrorAction SilentlyContinue))
Check 'stays hidden after a quiet install' (-not (Popup))

# A plain text box in its own process, which writes what it holds to a file.
$log = Join-Path $env:TEMP 'mote-test.txt'; Remove-Item $log -ErrorAction SilentlyContinue
$box = @"
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
`$f = New-Object Windows.Forms.Form; `$f.Text = 'Mote test'; `$f.StartPosition = 'Manual'; `$f.Location = '80,60'; `$f.Size = '760,620'; `$f.BackColor = 'White'; `$f.TopMost = `$true
`$t = New-Object Windows.Forms.TextBox; `$t.Multiline = `$true; `$t.Dock = 'Fill'; `$t.Font = New-Object Drawing.Font 'Segoe UI', 20; `$t.Text = 'Ship it Friday '; `$f.Controls.Add(`$t)
`$f.Add_Shown({ `$f.Activate(); `$t.Focus(); `$t.SelectionStart = `$t.TextLength })
`$m = New-Object Windows.Forms.Timer; `$m.Interval = 200; `$m.Add_Tick({ [IO.File]::WriteAllText('$log', `$t.Text) }); `$m.Start()
[Windows.Forms.Application]::Run(`$f)
"@
$host1 = Start-Process powershell -ArgumentList '-NoProfile', '-STA', '-EncodedCommand', ([Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($box))) -NoNewWindow -PassThru
for ($i = 0; $i -lt 60 -and -not (Test-Path $log); $i++) { Start-Sleep -Milliseconds 500 }
Start-Sleep 2
[U]::SetCursorPos(400, 300) | Out-Null; [U]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero); [U]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero); Start-Sleep -Milliseconds 400
Tap 0x23
Check 'text box has focus' ((Front) -like 'WindowsForms*') (Front)
function Text { Start-Sleep -Milliseconds 900; [IO.File]::ReadAllText($log) }

Down 0x12; Tap 0x45; Up 0x12; Start-Sleep 2
Check 'Alt + E opens the picker' (Popup); Check 'picker has the keyboard' ((Front) -eq 'MoteEmojiPicker') (Front); Shot '1-open'
Word 'rocket'; Start-Sleep 1; Shot '2-search'
Tap 0x0D; $t = Text; Check 'Enter inserts the emoji' ($t -eq ('Ship it Friday ' + [char]::ConvertFromUtf32(0x1F680))) $t; Check 'picker closes' (-not (Popup)); Shot '3-inserted'

[U]::SetCursorPos(300, 250) | Out-Null; Down 0x11; Start-Sleep -Milliseconds 60
[U]::mouse_event(8, 0, 0, 0, [UIntPtr]::Zero); Start-Sleep -Milliseconds 60; [U]::mouse_event(16, 0, 0, 0, [UIntPtr]::Zero); Up 0x11; Start-Sleep 2
Check 'Ctrl + right-click opens the picker' (Popup); Shot '4-mouse'
Word 'ship'; Start-Sleep 1; Down 0x10; Tap 0x0D; Up 0x10
for ($i = 0; $i -lt 4; $i++) { Tap 8 }; Word 'party'; Start-Sleep 1; Shot '5-several'; Tap 0x0D; $t = Text
Check 'Shift + Enter collects several' ($t.EndsWith([char]::ConvertFromUtf32(0x1F680) + [char]::ConvertFromUtf32(0x1F680) + [char]::ConvertFromUtf32(0x1F389))) $t

Down 0x12; Tap 0x45; Up 0x12; Start-Sleep 1; Tap 0x1B; Start-Sleep 1; Check 'Esc closes it' (-not (Popup)); Check 'focus goes back to the text box' ((Front) -like 'WindowsForms*') (Front)

$p = Start-Process $Setup '--install --quiet' -PassThru; Check 'updating over a running copy' ($p.WaitForExit(30000) -and $p.ExitCode -eq 0) "code $($p.ExitCode)"; Start-Sleep 2
Check 'running after the update' (@(Get-Process Mote -ErrorAction SilentlyContinue).Count -eq 1)
Check 'recent emoji kept' ([IO.File]::ReadAllText("$env:APPDATA\Mote\settings.txt") -match ('recent=' + [char]::ConvertFromUtf32(0x1F389)))

$p = Start-Process $exe '--uninstall --quiet' -PassThru; $p.WaitForExit(30000) | Out-Null; Start-Sleep 6
Check 'uninstall removes everything' (-not (Test-Path $exe) -and -not (Test-Path $lnk) -and -not (Test-Path $un) -and -not (RunValue)) "exe $(Test-Path $exe) lnk $(Test-Path $lnk) key $(Test-Path $un) run $(RunValue)"
Check 'not running' (-not (Get-Process Mote -ErrorAction SilentlyContinue))
Stop-Process -Id $host1.Id -Force -ErrorAction SilentlyContinue
if ($script:bad) { "$($script:bad) failed"; exit 1 } else { 'All passed' }
