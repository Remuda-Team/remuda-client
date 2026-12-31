<#
Records what is in a folder, and compares two records. Reads the folder and never writes to it.

  snapshot.ps1 -Folder <folder> -Out <file.csv>
  snapshot.ps1 -Compare <before.csv> <after.csv>

Exit codes: 0 no differences, 1 differences, 2 something went wrong.
#>
param(
  [string]$Folder,
  [string]$Out,
  [string]$Compare,
  [Parameter(Position = 0)][string]$With
)
$ErrorActionPreference = 'Stop'
$header = '"Path","Size","Modified","Sha256"'
# Larger files are compared by size and time only, to keep this quick.
$hashBelow = 64MB

function Get-FullPath($path) {
  [IO.Path]::GetFullPath($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($path))
}

function Read-Snapshot($path) {
  $lines = [IO.File]::ReadAllLines((Get-FullPath $path))
  if ($lines.Count -eq 0 -or $lines[0] -ne $header) { throw "Not a snapshot: $path" }
  $rows = @{}
  foreach ($row in ($lines | ConvertFrom-Csv)) {
    $rows[$row.Path] = "$($row.Size)|$($row.Modified)|$($row.Sha256)"
  }
  $rows
}

try {
  if ($Compare -and $With) {
    $before = Read-Snapshot $Compare
    $after = Read-Snapshot $With
    $differences = @(
      foreach ($path in $after.Keys) {
        if (-not $before.ContainsKey($path)) { "added $path" }
        elseif ($before[$path] -ne $after[$path]) { "changed $path" }
      }
      foreach ($path in $before.Keys) {
        if (-not $after.ContainsKey($path)) { "removed $path" }
      }
    )
    if ($differences.Count) {
      $differences | Sort-Object
      exit 1
    }
    "No differences. $($after.Count) files."
    exit 0
  }

  if (-not $Folder -or -not $Out) { throw 'Give -Folder and -Out, or -Compare and two files.' }
  $root = (Get-FullPath $Folder).TrimEnd('\') + '\'
  if (-not [IO.Directory]::Exists($root)) { throw "No such folder: $Folder" }
  $target = Get-FullPath $Out
  if ($target.StartsWith($root, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'The output file must be outside the folder.'
  }

  $sha = [Security.Cryptography.SHA256]::Create()
  $rows = @(
    foreach ($file in ([IO.DirectoryInfo]$root).EnumerateFiles('*', 'AllDirectories')) {
      $hash = ''
      if ($file.Length -lt $hashBelow) {
        $stream = $file.Open('Open', 'Read', 'ReadWrite, Delete')
        try { $hash = [BitConverter]::ToString($sha.ComputeHash($stream)) -replace '-' }
        finally { $stream.Dispose() }
      }
      [pscustomobject]@{
        Path     = $file.FullName.Substring($root.Length)
        Size     = $file.Length
        Modified = $file.LastWriteTimeUtc.ToString('o')
        Sha256   = $hash
      }
    }
  )
  $lines = @($header) + @($rows | ConvertTo-Csv -NoTypeInformation | Select-Object -Skip 1)
  [IO.File]::WriteAllLines($target, [string[]]$lines)
  "$($rows.Count) files recorded."
  exit 0
} catch {
  [Console]::Error.WriteLine($_.Exception.Message)
  exit 2
}
