# Tests tools/snapshot.ps1 on a folder of its own. Exits 1 if any check fails.
$ErrorActionPreference = 'Stop'
$tool = Join-Path $PSScriptRoot '..\tools\snapshot.ps1'
$root = Join-Path ([IO.Path]::GetTempPath()) "remuda-snapshot-$PID"
$game = Join-Path $root 'game'
$failed = 0

function Invoke-Tool {
  # Runs in its own PowerShell, as a person would run it, so that exit codes are real.
  $output = & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $tool @args
  [pscustomobject]@{ Code = $LASTEXITCODE; Text = ($output -join "`n") }
}
function Assert-Equal($name, $actual, $expected) {
  if ($actual -cne $expected) {
    Write-Output "FAILED $name`n  expected: $expected`n  actual:   $actual"
    $script:failed++
  }
}

try {
  New-Item -ItemType Directory -Force (Join-Path $game 'sub dir') | Out-Null
  $edited = Join-Path $game 'sub dir\data [1].bin'
  $removed = Join-Path $game 'old.txt'
  [IO.File]::WriteAllText($edited, 'aaaa')
  [IO.File]::WriteAllText($removed, 'x')
  $before = Join-Path $root 'before.csv'
  $after = Join-Path $root 'after.csv'

  Assert-Equal 'snapshot works' (Invoke-Tool -Folder $game -Out $before).Code 0
  Assert-Equal 'second snapshot works' (Invoke-Tool -Folder $game -Out $after).Code 0
  $same = Invoke-Tool -Compare $before $after
  Assert-Equal 'nothing changed: exit code' $same.Code 0
  Assert-Equal 'nothing changed: text' $same.Text 'No differences. 2 files.'

  # Same length and same time, so only the hash can tell.
  $time = [IO.File]::GetLastWriteTimeUtc($edited)
  [IO.File]::WriteAllText($edited, 'bbbb')
  [IO.File]::SetLastWriteTimeUtc($edited, $time)
  Remove-Item -LiteralPath $removed
  [IO.File]::WriteAllText((Join-Path $game ('n' + [char]0xE9 + 'w.txt')), 'x')
  Invoke-Tool -Folder $game -Out $after | Out-Null
  $changed = Invoke-Tool -Compare $before $after
  Assert-Equal 'changes: exit code' $changed.Code 1
  $lines = @($changed.Text -split "`n" | Sort-Object)
  Assert-Equal 'changes: count' $lines.Count 3
  Assert-Equal 'changes: added' ($lines[0] -like 'added n*w.txt') $true
  Assert-Equal 'changes: changed' $lines[1] 'changed sub dir\data [1].bin'
  Assert-Equal 'changes: removed' $lines[2] 'removed old.txt'

  # It must never write into the folder it is watching.
  $inside = Join-Path $game 'snapshot.csv'
  Assert-Equal 'output inside the folder is refused' (Invoke-Tool -Folder "$game\" -Out $inside).Code 2
  Assert-Equal 'and nothing is written' (Test-Path -LiteralPath $inside) $false

  # A broken snapshot must not look like "nothing changed".
  $empty = Join-Path $root 'empty.csv'
  [IO.File]::WriteAllText($empty, '')
  Assert-Equal 'empty snapshot is an error' (Invoke-Tool -Compare $empty $empty).Code 2
  Assert-Equal 'missing snapshot is an error' (Invoke-Tool -Compare $before "$root\none.csv").Code 2
  Assert-Equal 'missing folder is an error' (Invoke-Tool -Folder "$root\none" -Out $after).Code 2
} finally {
  Remove-Item -Recurse -Force -LiteralPath $root -ErrorAction SilentlyContinue
}
if ($failed) { exit 1 }
Write-Output 'All snapshot checks passed.'
