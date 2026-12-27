# Capture windows of a running build with synthetic data only.
# PrintWindow asks one window to draw itself, so other windows and the taskbar
# cannot appear. Windows may tint the Mica background with blurred wallpaper
# colors. Requires an interactive desktop.
param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$Output,
    [ValidateSet('full', 'partial', 'unavailable', 'empty')][string]$Scenario = 'full',
    [ValidateSet('winui', 'classic')][string]$Interface = 'winui',
    [string]$Prefix = '',
    # Also change the counters and save the window again without using it.
    [switch]$Update,
    # Path of the built waiting_program. Also run harmless programs with the names of agents.
    [string]$Agents = ''
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes, System.Drawing
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Text;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
public static class Capture {
    [StructLayout(LayoutKind.Sequential)] struct Rect { public int L, T, R, B; }
    delegate bool EnumProc(IntPtr window, IntPtr data);
    [DllImport("user32")] static extern bool EnumWindows(EnumProc callback, IntPtr data);
    [DllImport("user32")] static extern int GetWindowThreadProcessId(IntPtr window, out int pid);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr w, StringBuilder t, int n);
    [DllImport("user32")] static extern bool PrintWindow(IntPtr window, IntPtr dc, int flags);
    [DllImport("dwmapi")] static extern int DwmGetWindowAttribute(IntPtr w, int a, out Rect r, int size);
    [DllImport("user32")] static extern bool GetWindowRect(IntPtr window, out Rect rect);
    [DllImport("user32")] public static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32")] public static extern bool PostMessageW(IntPtr window, int message, IntPtr w, IntPtr l);
    [DllImport("user32")] public static extern bool SetProcessDpiAwarenessContext(IntPtr context);

    public static IntPtr Find(int pid, string prefix) {
        IntPtr found = IntPtr.Zero;
        EnumWindows((window, data) => {
            int owner;
            GetWindowThreadProcessId(window, out owner);
            if (owner != pid) return true;
            var title = new StringBuilder(256);
            GetWindowText(window, title, title.Capacity);
            if (!title.ToString().StartsWith(prefix, StringComparison.Ordinal)) return true;
            found = window;
            return false;
        }, IntPtr.Zero);
        return found;
    }

    public static void Save(IntPtr window, string path) {
        Rect whole, visible;
        GetWindowRect(window, out whole);
        if (DwmGetWindowAttribute(window, 9, out visible, 16) != 0) visible = whole;
        using (var image = new Bitmap(whole.R - whole.L, whole.B - whole.T, PixelFormat.Format24bppRgb)) {
            using (var graphics = Graphics.FromImage(image)) {
                var dc = graphics.GetHdc();
                var drawn = PrintWindow(window, dc, 2);
                graphics.ReleaseHdc(dc);
                if (!drawn) throw new InvalidOperationException("The window could not be drawn");
            }
            // Drop the invisible resize border around the visible frame.
            var frame = new Rectangle(visible.L - whole.L, visible.T - whole.T,
                                      visible.R - visible.L, visible.B - visible.T);
            using (var cropped = image.Clone(frame, PixelFormat.Format24bppRgb))
                cropped.Save(path, ImageFormat.Png);
        }
    }
}
'@
[Capture]::SetProcessDpiAwarenessContext([IntPtr](-4)) | Out-Null

function Wait-Until([scriptblock]$Check, [string]$Failure) {
    $deadline = [DateTime]::UtcNow.AddSeconds(10)
    do {
        if ($app.HasExited) { throw "The app exited with code $($app.ExitCode)" }
        if (& $Check) { return }
        Start-Sleep -Milliseconds 100
    } while ([DateTime]::UtcNow -lt $deadline)
    throw $Failure
}

function Get-Elements([IntPtr]$Window) {
    [System.Windows.Automation.AutomationElement]::FromHandle($Window).FindAll(
        [System.Windows.Automation.TreeScope]::Descendants, [System.Windows.Automation.Condition]::TrueCondition)
}

function Save-Window([IntPtr]$Window, [string]$Name) {
    Start-Sleep -Milliseconds 700
    $file = Join-Path $Output "$Prefix$Name.png"
    [Capture]::Save($Window, $file)
    Write-Output "Saved $Prefix$Name.png"
}

$Output = (New-Item -ItemType Directory -Force -Path $Output).FullName
$directory = Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid().ToString())
python (Join-Path $PSScriptRoot 'synthetic_profile.py') $directory --scenario $Scenario | Out-Null
if ($LASTEXITCODE) { throw 'Unable to create the synthetic profile' }
$app = $null
$running = $null
try {
    if ($Agents) {
        $helper = New-Object System.Diagnostics.ProcessStartInfo
        $helper.FileName = (Get-Command python).Source
        $script = Join-Path $PSScriptRoot 'synthetic_agents.py'
        $program = (Resolve-Path -LiteralPath $Agents).Path
        $helper.Arguments = "-B `"$script`" `"$program`" --home `"$directory`" --codex-home `"$directory`""
        $helper.UseShellExecute = $false
        $helper.RedirectStandardInput = $true
        $helper.RedirectStandardOutput = $true
        $running = [System.Diagnostics.Process]::Start($helper)
        if ($running.StandardOutput.ReadLine() -ne 'Running') { throw 'The synthetic agents did not start' }
    }
    $start = New-Object System.Diagnostics.ProcessStartInfo
    $start.FileName = (Resolve-Path -LiteralPath $Executable).Path
    $start.UseShellExecute = $false
    foreach ($name in 'CODEX_HOME', 'CODEX_SQLITE_HOME', 'CLAUDE_CONFIG_DIR', 'XDG_DATA_HOME',
                      'USERPROFILE', 'APPDATA', 'LOCALAPPDATA') {
        $start.EnvironmentVariables[$name] = $directory
    }
    $start.EnvironmentVariables['PATH'] = "$directory\bin;$env:SystemRoot\System32"
    # Hides the real agents of this computer.
    $start.EnvironmentVariables['AUM_TEST_ROOT'] = "$PID"
    $app = [System.Diagnostics.Process]::Start($start)
    Wait-Until { [Capture]::Find($app.Id, 'Agent Usage Monitor') -ne [IntPtr]::Zero } 'Missing main window'
    $main = [Capture]::Find($app.Id, 'Agent Usage Monitor')
    if ($Interface -eq 'winui') {
        Wait-Until { [Capture]::Find($app.Id, 'Local usage') -ne [IntPtr]::Zero } 'Missing panel'
        $panel = [Capture]::Find($app.Id, 'Local usage')
        # Simulate selecting the notification icon without moving the pointer.
        [Capture]::PostMessageW($main, 0x8001, [IntPtr]::Zero, [IntPtr]0x10400) | Out-Null
        Wait-Until { [Capture]::IsWindowVisible($panel) } 'The panel did not open'
        Save-Window $panel 'panel-collapsed'
        foreach ($element in Get-Elements $panel) {
            $pattern = $null
            if ($element.TryGetCurrentPattern([System.Windows.Automation.ExpandCollapsePattern]::Pattern, [ref]$pattern)) {
                $pattern.Expand()
            }
        }
        Save-Window $panel 'panel-expanded'
        foreach ($element in Get-Elements $panel) {
            $pattern = $null
            if ($element.TryGetCurrentPattern([System.Windows.Automation.ScrollPattern]::Pattern, [ref]$pattern) -and
                $pattern.Current.VerticallyScrollable) {
                $pattern.SetScrollPercent(-1, 100)
                Save-Window $panel 'panel-expanded-end'
                break
            }
        }
        $open = Get-Elements $panel | Where-Object { $_.Current.AutomationId -eq 'Open' } | Select-Object -First 1
        if (!$open) { throw 'The panel closed during the capture. It hides when another window takes focus. Try again.' }
        $open.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke()
    } else {
        # IDC_OPEN is the documented command of the dialog-based interface.
        [Capture]::PostMessageW($main, 0x111, [IntPtr]109, [IntPtr]::Zero) | Out-Null
    }
    Wait-Until { [Capture]::IsWindowVisible($main) } 'The main window did not open'
    Start-Sleep -Milliseconds 600
    Save-Window $main 'window'
    if ($Update) {
        python (Join-Path $PSScriptRoot 'synthetic_profile.py') $directory --update
        if ($LASTEXITCODE) { throw 'Unable to change the synthetic profile' }
        Start-Sleep -Seconds 3
        Save-Window $main 'window-updated'
    }
} finally {
    if ($app -and !$app.HasExited) { $app.Kill(); $app.WaitForExit() }
    if ($running) {
        # The synthetic agents end with their input.
        $running.StandardInput.Close()
        $running.WaitForExit()
    }
    # The directory was created above with a random name and synthetic files only.
    if (Test-Path -LiteralPath $directory) { Remove-Item -Recurse -LiteralPath $directory }
}
