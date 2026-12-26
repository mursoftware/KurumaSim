param(
    [int]$Port = 8765,
    [string]$Aerial = '',
    [switch]$NoBrowser
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$python = Join-Path $root '.codex-debug/course-venv/Scripts/python.exe'
if (-not (Test-Path -LiteralPath $python)) {
    $command = Get-Command python -ErrorAction SilentlyContinue
    if ($command -and $command.Source -notmatch 'WindowsApps') {
        $python = $command.Source
    } else {
        $managed = Join-Path ([Environment]::GetFolderPath('ApplicationData')) 'uv/python'
        $candidates = @(Get-ChildItem -LiteralPath $managed -Directory -ErrorAction SilentlyContinue |
            Where-Object { $_.Name -like 'cpython-3.*' } |
            Sort-Object LastWriteTime -Descending |
            ForEach-Object { Join-Path $_.FullName 'python.exe' } |
            Where-Object { Test-Path -LiteralPath $_ })
        if ($candidates.Count -eq 0) { throw 'Python 3.10 以降をインストールしてください。' }
        $python = $candidates[0]
    }
}
$arguments = @((Join-Path $PSScriptRoot 'server.py'), '--port', "$Port")
if ($Aerial) { $arguments += @('--aerial', (Resolve-Path -LiteralPath $Aerial).Path) }
if (-not $NoBrowser) { $arguments += '--open' }
& $python @arguments
exit $LASTEXITCODE
