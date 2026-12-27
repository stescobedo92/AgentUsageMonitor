# Run in a separate Windows PowerShell process with a desktop and WinUI 3.
param(
    [Parameter(Mandatory)][string]$Executable,
    # Path of the built waiting_program. Without it, the live view is not tested.
    [string]$Agents = '',
    [switch]$Keyboard
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes, System.Windows.Forms
Add-Type -TypeDefinition @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class MonitorTest {
    private delegate bool EnumProc(IntPtr window, IntPtr data);
    [DllImport("user32")] static extern bool EnumWindows(EnumProc callback, IntPtr data);
    [DllImport("user32")] static extern int GetWindowThreadProcessId(IntPtr window, out int pid);
    [DllImport("user32", CharSet=CharSet.Unicode)]
    static extern int GetWindowText(IntPtr window, StringBuilder text, int length);
    [DllImport("user32")] public static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32")] public static extern bool SetForegroundWindow(IntPtr hwnd);
    [DllImport("user32")] public static extern bool PostMessageW(IntPtr window, int message, IntPtr w, IntPtr l);

    public static IntPtr Find(int pid, string name) {
        IntPtr found = IntPtr.Zero;
        EnumWindows((window,data) => {
            int owner;
            GetWindowThreadProcessId(window, out owner);
            if (pid != owner) return true;
            var title = new StringBuilder(256);
            GetWindowText(window, title, title.Capacity);
            if (title.ToString() != name) return true;
            found = window;
            return false;
        }, IntPtr.Zero);
        return found;
    }
}
'@

function Wait-MonitorState([scriptblock]$Check, [string]$Failure) {
    $deadline = [DateTime]::UtcNow.AddSeconds(10)
    do {
        if ($app.HasExited) { throw "Process exited with code $($app.ExitCode)" }
        if (& $Check) { return }
        Start-Sleep -Milliseconds 100
    } while ([DateTime]::UtcNow -lt $deadline)
    throw $Failure
}

function Get-MonitorElements([IntPtr]$Window) {
    $root = [System.Windows.Automation.AutomationElement]::FromHandle($Window)
    $root.FindAll([System.Windows.Automation.TreeScope]::Descendants,
                  [System.Windows.Automation.Condition]::TrueCondition)
}

function Invoke-MonitorButton([IntPtr]$Window, [string]$Id) {
    Wait-MonitorState {
        $candidate = Get-MonitorElements $Window | Where-Object { $_.Current.AutomationId -eq $Id } | Select-Object -First 1
        $candidate -and $candidate.Current.IsEnabled -and $candidate.Current.IsKeyboardFocusable
    } "Inaccessible button $Id"
    $control = Get-MonitorElements $Window | Where-Object { $_.Current.AutomationId -eq $Id } | Select-Object -First 1
    if (!$control -or !$control.Current.IsKeyboardFocusable) { throw "Inaccessible button $Id" }
    $control.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke()
}

function Test-MonitorText([IntPtr]$Window, [string]$Pattern) {
    $names = Get-MonitorElements $Window | ForEach-Object { $_.Current.Name }
    return [bool]($names -match $Pattern)
}

function Get-MonitorCard([string]$Name) {
    Get-MonitorElements $panel | Where-Object { $_.Current.AutomationId -eq $Name } | Select-Object -First 1
}

function Get-MonitorExpansion([string]$Name) {
    $card = Get-MonitorCard $Name
    if (!$card -or !$card.Current.IsKeyboardFocusable) { throw "Cannot focus $Name" }
    $card.GetCurrentPattern([System.Windows.Automation.ExpandCollapsePattern]::Pattern)
}

function Send-PanelKey([string]$Key) {
    $focus = [System.Windows.Automation.AutomationElement]::FocusedElement
    if (![MonitorTest]::IsWindowVisible($panel) -or [MonitorTest]::GetForegroundWindow() -ne $panel -or
        $focus.Current.ProcessId -ne $app.Id) {
        throw 'Panel no longer has focus, aborting keyboard input'
    }
    [System.Windows.Forms.SendKeys]::SendWait($Key)
    Start-Sleep -Milliseconds 350
    if (![MonitorTest]::IsWindowVisible($panel)) { throw 'The panel closed during keyboard navigation' }
}

$directory = New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid().ToString()))
$cache = Join-Path $directory.FullName 'stats-cache.json'
$shim = Join-Path $directory.FullName 'gemini.cmd'
$app = $null
$fake = $null
$claudeCommand = Join-Path $directory.FullName '.local\bin\claude.exe'
try {
    Set-Content -LiteralPath $shim -Encoding Ascii -Value 'exit 1'
    Set-Content -LiteralPath $cache -Encoding Ascii -Value '{"modelUsage":{"m":{"inputTokens":251,"outputTokens":51}},"totalSessions":3}'
    $start = New-Object System.Diagnostics.ProcessStartInfo
    $start.FileName = (Resolve-Path -LiteralPath $Executable).Path
    $start.UseShellExecute = $false
    foreach ($name in 'CODEX_SQLITE_HOME','CLAUDE_CONFIG_DIR','XDG_DATA_HOME','USERPROFILE','APPDATA','LOCALAPPDATA') {
        $start.EnvironmentVariables[$name] = $directory.FullName
    }
    $start.EnvironmentVariables['PATH'] = "$($directory.FullName);$env:SystemRoot\System32"
    # Hides the real agents of this computer.
    $start.EnvironmentVariables['AUM_TEST_ROOT'] = "$PID"
    $app = [System.Diagnostics.Process]::Start($start)
    Wait-MonitorState { [MonitorTest]::Find($app.Id, 'Local usage') -ne [IntPtr]::Zero } 'Missing panel'
    $panel = [MonitorTest]::Find($app.Id, 'Local usage')
    $main = [MonitorTest]::Find($app.Id, 'Agent Usage Monitor')
    Start-Sleep -Milliseconds 400
    if ([MonitorTest]::IsWindowVisible($main) -or [MonitorTest]::IsWindowVisible($panel)) { throw 'Unexpected window on startup' }
    # NOTIFYICON_VERSION_4, icon ID 1, NIN_SELECT. Do not move the user's pointer.
    [MonitorTest]::PostMessageW($main, 0x8001, 0, 0x10400) | Out-Null
    Wait-MonitorState { [MonitorTest]::IsWindowVisible($panel) -and (Get-MonitorCard 'Gemini CLI') } 'Missing compact heading'
    Start-Sleep -Milliseconds 350
    $root = [System.Windows.Automation.AutomationElement]::FromHandle($panel)
    $collapsedHeight = $root.Current.BoundingRectangle.Height
    $claude = Get-MonitorExpansion 'Claude Code'
    $gemini = Get-MonitorExpansion 'Gemini CLI'
    if ($claude.Current.ExpandCollapseState -ne 'Collapsed' -or $gemini.Current.ExpandCollapseState -ne 'Collapsed') {
        throw 'All cards should start collapsed'
    }
    if ($Keyboard) {
        $close = Get-MonitorCard 'Close'
        if ([MonitorTest]::GetForegroundWindow() -ne $panel) {
            [MonitorTest]::SetForegroundWindow($panel) | Out-Null
            $close.SetFocus()
            Start-Sleep -Milliseconds 200
        }
        # Foreground activation and focus inside XAML are separate transitions.
        # Never send input to an unrelated foreground process.
        Wait-MonitorState { [MonitorTest]::GetForegroundWindow() -eq $panel } 'No foreground permission to test keys'
        if (![MonitorTest]::IsWindowVisible($panel)) { throw 'Panel lost visibility during activation' }
        $close.SetFocus()
        Wait-MonitorState {
            $focused = [System.Windows.Automation.AutomationElement]::FocusedElement
            $focused.Current.ProcessId -eq $app.Id -and $focused.Current.AutomationId -eq 'Close'
        } 'Close button did not receive keyboard focus'
        Send-PanelKey '{TAB}'
        if ([System.Windows.Automation.AutomationElement]::FocusedElement.Current.AutomationId -ne 'Claude Code') {
            throw 'Tab did not reach the first card header'
        }
        Send-PanelKey ' '
    } else {
        $claude.Expand()
        Start-Sleep -Milliseconds 400
    }
    if ($claude.Current.ExpandCollapseState -ne 'Expanded') { throw 'The first card did not expand' }
    Wait-MonitorState { Test-MonitorText $panel '251\s+tokens' } 'Missing compact metric'
    if ($root.Current.BoundingRectangle.Height -le $collapsedHeight) { throw 'Panel height did not grow' }
    if ($gemini.Current.ExpandCollapseState -ne 'Collapsed') { throw 'Cards are not independent' }
    if ($Keyboard) { Send-PanelKey '{ENTER}' } else { $claude.Collapse(); Start-Sleep -Milliseconds 400 }
    if ($claude.Current.ExpandCollapseState -ne 'Collapsed') { throw 'The first card did not collapse' }
    Wait-MonitorState { $root.Current.BoundingRectangle.Height -le $collapsedHeight + 2 } 'Panel height did not shrink'
    if ($Keyboard) {
        Send-PanelKey '{ENTER}'
        Send-PanelKey '{TAB}'
        Send-PanelKey ' '
        Write-Output 'Tab, Space and Enter OK'
    } else {
        $claude.Expand()
        $gemini.Expand()
        Start-Sleep -Milliseconds 400
    }
    if ($gemini.Current.ExpandCollapseState -ne 'Expanded') { throw 'The second card was not reachable' }
    if ($claude.Current.ExpandCollapseState -ne 'Expanded') { throw 'Expanding a second card hid the first' }
    Wait-MonitorState { Test-MonitorText $panel 'No compatible local source' } 'Missing unavailable-source explanation'
    $gemini.Collapse()
    Invoke-MonitorButton $panel 'Refresh'
    Wait-MonitorState { (Get-MonitorCard 'Refresh').Current.IsEnabled } 'Refresh not complete'
    if ((Get-MonitorExpansion 'Claude Code').Current.ExpandCollapseState -ne 'Expanded') { throw 'Refresh collapsed the first card' }
    Write-Output 'Expand/collapse, independent headers and adaptive height OK'
    Invoke-MonitorButton $panel 'Open'
    Wait-MonitorState { [MonitorTest]::IsWindowVisible($main) -and (Test-MonitorText $main '3\s+sessions') } 'Missing detailed metric'
    Set-Content -LiteralPath $cache -Encoding Ascii -Value '{"modelUsage":{"m":{"inputTokens":88,"outputTokens":9}},"totalSessions":3}'
    Wait-MonitorState { Test-MonitorText $main '88\s+tokens' } 'A change did not appear by itself'
    if (Test-MonitorText $main '251\s+tokens') { throw 'Stale data after an automatic update' }
    Write-Output 'Automatic update OK'
    if ($Agents) {
        Wait-MonitorState { Test-MonitorText $main 'No agents are running' } 'Missing live view'
        New-Item -ItemType Directory -Path (Split-Path $claudeCommand) | Out-Null
        Copy-Item -LiteralPath $Agents -Destination $claudeCommand
        $helper = New-Object System.Diagnostics.ProcessStartInfo
        $helper.FileName = $claudeCommand
        $helper.UseShellExecute = $false
        $helper.CreateNoWindow = $true
        $helper.RedirectStandardInput = $true
        $fake = [System.Diagnostics.Process]::Start($helper)
        Wait-MonitorState { Test-MonitorText $main "^Claude Code, Confirmed, Running for .*PID $($fake.Id)$" } 'The running agent did not appear'
        $fake.StandardInput.Close()
        $fake.WaitForExit()
        Wait-MonitorState { !(Test-MonitorText $main 'PID ') -and (Test-MonitorText $main 'No agents are running') } 'The ended agent did not disappear'
        Write-Output 'Live agents OK'
    }
    Set-Content -LiteralPath $cache -Encoding Ascii -Value '{"modelUsage":{"m":{"inputTokens":46,"outputTokens":7}}}'
    Invoke-MonitorButton $main 'Refresh'
    Wait-MonitorState { Test-MonitorText $main '46\s+tokens' } 'Refresh failed'
    if (Test-MonitorText $main '251\s+tokens') { throw 'Stale data' }
    [MonitorTest]::PostMessageW($main, 0x10, 0, 0) | Out-Null
    Wait-MonitorState { ![MonitorTest]::IsWindowVisible($main) } 'Close did not hide the window'
    [MonitorTest]::PostMessageW($main, 0x8001, 0, 0x10400) | Out-Null
    Wait-MonitorState { [MonitorTest]::IsWindowVisible($panel) -and (Test-MonitorText $panel '46\s+tokens') } 'Reopening panel failed'
    Invoke-MonitorButton $panel 'Exit'
    if (!$app.WaitForExit(5000) -or $app.ExitCode -ne 0) { throw 'Exit failed' }
    Write-Output 'WinUI 3 startup, accessible panel, full view, refresh, hide, reopen and exit OK'
} catch {
    if ($_.Exception.Message -eq 'No foreground permission to test keys') {
        Write-Output 'SKIPPED - No foreground permission to test keys. No keys were sent.'
        exit 2
    }
    throw
} finally {
    if ($app -and !$app.HasExited) { $app.Kill() }
    if ($fake -and !$fake.HasExited) { $fake.StandardInput.Close(); $fake.WaitForExit() }
    if (Test-Path -LiteralPath $claudeCommand) {
        Remove-Item -LiteralPath $claudeCommand
        Remove-Item -LiteralPath (Split-Path $claudeCommand)
        Remove-Item -LiteralPath (Join-Path $directory.FullName '.local')
    }
    if (Test-Path -LiteralPath $cache) { Remove-Item -LiteralPath $cache }
    if (Test-Path -LiteralPath $shim) { Remove-Item -LiteralPath $shim }
    if (!(Get-ChildItem -Force -LiteralPath $directory.FullName)) { Remove-Item -LiteralPath $directory.FullName }
}
