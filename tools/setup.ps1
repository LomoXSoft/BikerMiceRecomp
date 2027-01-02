<#
Builds BikerMiceRecomp on Windows from the player's own cartridge dump.

Downloads portable build tools from their official sources, each checked against the
SHA-256 below, and builds the game. Everything stays in the game's folder:
  game\          the finished game, with a copy of the dump in game\roms
  build-tools\   the tools, kept so that updates are quick
  install.log    what happened
Nothing is installed in Windows, and nothing is uploaded.

Run by prepare.bat (RecompLauncher) and install.bat (double-click). Arguments:
  --dir=<folder>         the game's folder (default: where the release was unpacked)
  --game=<file>          the dump: .sfc, .smc or a .zip with one inside. Left out, the
                         copy in game\roms is used.
  --delete-build-files   delete build-tools afterwards
  --interactive          ask for whatever is missing
#>
# A batch file started from PowerShell 7 can pass its module path to Windows
# PowerShell 5.1. Use this installer process's own modules for Get-FileHash.
$env:PSModulePath = "$PSHOME\Modules"
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
try { [Console]::OutputEncoding = New-Object Text.UTF8Encoding $false } catch { }
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$DOWNLOADS = [ordered]@{
  compiler = @{ name = 'llvm-mingw 20261215'; size = 190743735; strip = 1
    required = 'bin\x86_64-w64-mingw32-clang.exe', 'bin\x86_64-w64-mingw32-windres.exe', 'bin\ld.lld.exe'
    url = 'https://github.com/mstorsjo/llvm-mingw/releases/download/20261215/llvm-mingw-20261215-ucrt-x86_64.zip'
    sha = '3a8a99a53ba23f48e8f9c41214e3170a97aeb1b0b7d9dd2eb4e2c514669a2797'
    skip = '*/aarch64-w64-mingw32', '*/arm64ec-w64-mingw32', '*/armv7-w64-mingw32', '*/i686-w64-mingw32', '*/python', '*/share' }
  cmake = @{ name = 'CMake 4.4.5'; size = 54434112; strip = 1
    required = 'bin\cmake.exe'
    url = 'https://github.com/Kitware/CMake/releases/download/v4.4.5/cmake-4.4.5-windows-x86_64.zip'
    sha = '326c826486d46a23cf9d5a1c9ee3a567d427bdd02c4a34071937a2a675cff004'
    skip = '*/doc', '*/man' }
  ninja = @{ name = 'Ninja 1.13.2'; size = 291570; strip = 0
    required = 'ninja.exe'
    url = 'https://github.com/ninja-build/ninja/releases/download/v1.13.2/ninja-win.zip'
    sha = '07fc8261b42b20e71d1720b39068c2e14ffcee6396b76fb7a795fb460b78dc65' }
  python = @{ name = 'Python 3.12.10'; size = 11133606; strip = 0
    required = 'python.exe'
    url = 'https://www.python.org/ftp/python/3.12.10/python-3.12.10-embed-amd64.zip'
    sha = '4acbed6dd1c744b0376e3b1cf57ce906f9dc9e95e68824584c8099a63025a3c3' }
  sdl = @{ name = 'SDL2 2.32.10'; size = 14260563; strip = 1
    required = 'x86_64-w64-mingw32\bin\SDL2.dll', 'x86_64-w64-mingw32\lib\cmake\SDL2\sdl2-config.cmake'
    url = 'https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-devel-2.32.10-mingw.zip'
    sha = 'f15cff5fca62ec9381a016ef1d42a95c638cd72d2f226ba5781c76fe43dbd1ac' }
}
$ROMS = @{
  '3ea3d8b7cf36eba21a9b180a80b645ee0e221bc0' = 'usa'
  '6c96e44379ee4cef5556b52cb8205b4a8d50a09b' = 'eur'
}
$ROM_SIZE = 1048576

$dir = ''; $game = ''; $delete = $false; $interactive = $false
foreach ($a in $args) {
  $s = [string]$a
  if ($s -like '--dir=*') { $dir = $s.Substring(6) }
  elseif ($s -like '--game=*') { $game = $s.Substring(7) }
  elseif ($s -eq '--delete-build-files') { $delete = $true }
  elseif ($s -eq '--interactive') { $interactive = $true }
  else { [Console]::Out.WriteLine("Unknown argument: $s"); exit 2 }
}
$src = Split-Path -Parent $PSScriptRoot
if (-not $dir) { $dir = if ((Split-Path -Leaf $src) -eq 'src') { Split-Path -Parent $src } else { $src } }
$dir = [IO.Path]::GetFullPath($dir.Trim().Trim('"'))
$game = $game.Trim().Trim('"')
$gameDir = Join-Path $dir 'game'
$romDir = Join-Path $gameDir 'roms'
$tools = Join-Path $dir 'build-tools'
$work = Join-Path $tools 'work'
$log = Join-Path $dir 'install.log'

function Write-Log([string]$text) { try { [IO.File]::AppendAllText($log, "$text`r`n") } catch { } }
function Say([string]$text) { [Console]::Out.WriteLine($text); Write-Log $text }
$script:lastProgress = ''
function Show-Progress([double]$fraction, [string]$text) {
  # RecompLauncher reads "progress <0..1> <text>", always with a dot.
  $line = [string]::Format([Globalization.CultureInfo]::InvariantCulture, 'progress {0:0.00} {1}', $fraction, $text)
  if ($line -eq $script:lastProgress) { return }
  $script:lastProgress = $line
  if ($interactive) { [Console]::Out.WriteLine(('[{0,3}%] {1}' -f [int]($fraction * 100), $text)) } else { [Console]::Out.WriteLine($line) }
}

function Read-Rom([string]$path) {
  # Returns the plain 1 MB image, or throws with a reason for the player.
  if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "The file does not exist: $path" }
  $bytes = $null
  if ([IO.Path]::GetExtension($path) -eq '.zip') {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    try { $zip = [IO.Compression.ZipFile]::OpenRead($path) } catch { throw 'The ZIP file is damaged or cannot be opened.' }
    try {
      $found = @($zip.Entries | Where-Object { $_.Length -in $ROM_SIZE, ($ROM_SIZE + 512) -and $_.Name -match '\.(sfc|smc|fig|swc|bin)$' })
      if ($found.Count -ne 1) { throw 'The ZIP file must contain one Biker Mice from Mars dump (.sfc or .smc).' }
      $in = $found[0].Open(); $out = New-Object IO.MemoryStream
      try { $in.CopyTo($out) } finally { $in.Dispose() }
      $bytes = $out.ToArray()
    } finally { $zip.Dispose() }
  } elseif ((Get-Item -LiteralPath $path).Length -in $ROM_SIZE, ($ROM_SIZE + 512)) {
    $bytes = [IO.File]::ReadAllBytes($path)
  }
  if ($bytes -and $bytes.Length -eq $ROM_SIZE + 512) { # header added by a copier
    $plain = New-Object byte[] $ROM_SIZE
    [Array]::Copy($bytes, 512, $plain, 0, $ROM_SIZE)
    $bytes = $plain
  }
  if ($bytes) {
    $sha1 = [Security.Cryptography.SHA1]::Create()
    $hash = -join ($sha1.ComputeHash($bytes) | ForEach-Object { $_.ToString('x2') })
    if ($ROMS.ContainsKey($hash)) { return @{ region = $ROMS[$hash]; bytes = $bytes } }
  }
  throw 'This is not a supported dump of Biker Mice from Mars (SNES, USA or Europe).'
}

# The stamp identifies the downloaded archive. A later cleanup can leave the
# stamp in place while removing an executable that CMake needs.
function Get-MissingToolFile([string]$key) {
  foreach ($file in $DOWNLOADS[$key].required) {
    $path = Join-Path $tools "$key\$file"
    if (![IO.File]::Exists($path) -or (Get-Item -LiteralPath $path -Force).Length -eq 0) { return $path }
  }
}

function Test-ToolCache([string]$key) {
  $stamp = Join-Path $tools "$key\.sha256"
  if (![IO.File]::Exists($stamp) -or [IO.File]::ReadAllText($stamp) -ne $DOWNLOADS[$key].sha) { return $false }
  $missingFile = Get-MissingToolFile $key
  if (!$missingFile) { return $true }
  Say "Missing or empty file: $missingFile. Reinstalling $($DOWNLOADS[$key].name)."
  return $false
}

function Get-Tool([string]$key, [double]$from, [double]$to) {
  $d = $DOWNLOADS[$key]
  $dest = Join-Path $tools $key
  $stamp = Join-Path $dest '.sha256'
  if (Test-Path -LiteralPath $dest) { Remove-Item -LiteralPath $dest -Recurse -Force }
  New-Item -ItemType Directory -Force -Path $dest | Out-Null
  $zip = Join-Path $tools "$key.zip"
  if (-not ((Test-Path -LiteralPath $zip) -and (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -eq $d.sha)) {
    Write-Log "Downloading $($d.url)"
    $part = "$zip.part"
    for ($try = 1; ; $try++) {
      try {
        $request = [Net.HttpWebRequest]::Create($d.url)
        $request.UserAgent = 'setup-script'
        $request.ReadWriteTimeout = 60000
        $response = $request.GetResponse()
        $in = $response.GetResponseStream(); $out = [IO.File]::Create($part)
        try {
          $buffer = New-Object byte[] 1048576; $got = 0
          while (($n = $in.Read($buffer, 0, $buffer.Length)) -gt 0) {
            $out.Write($buffer, 0, $n); $got += $n
            $share = [math]::Min(1, $got / $d.size)
            Show-Progress ($from + ($to - $from) * 0.8 * $share) ('Downloading {0} ({1} of {2} MB)' -f $d.name, [int]($got / 1MB), [int]($d.size / 1MB))
          }
        } finally { $out.Dispose(); $in.Dispose(); $response.Dispose() }
        $hash = (Get-FileHash -LiteralPath $part -Algorithm SHA256).Hash
        if ($hash -ne $d.sha) { throw "the file is damaged or was changed (SHA-256 $hash)" }
        Move-Item -LiteralPath $part -Destination $zip -Force
        break
      } catch {
        Write-Log "Attempt ${try}: $($_.Exception.Message)"
        if (Test-Path -LiteralPath $part) { Remove-Item -LiteralPath $part -Force }
        if ($try -ge 3) { throw "$($d.name) could not be downloaded: $($_.Exception.Message)" }
        Start-Sleep -Seconds 3
      }
    }
  }
  Show-Progress ($from + ($to - $from) * 0.85) "Unpacking $($d.name)"
  # Windows' own tar; relative paths, because it mangles accents in absolute ones.
  $tarArgs = @('-xf', "..\$key.zip")
  if ($d.strip) { $tarArgs += "--strip-components=$($d.strip)" }
  foreach ($x in @($d.skip | Where-Object { $_ })) { $tarArgs += "--exclude=$x" }
  Invoke-Tool (Join-Path $env:SystemRoot 'System32\tar.exe') $tarArgs $dest
  $missingFile = Get-MissingToolFile $key
  if ($missingFile) {
    throw "Missing or empty file after unpacking $($d.name): $missingFile. Check folder permissions and security software protection history, then retry setup."
  }
  [IO.File]::WriteAllText($stamp, $d.sha)
  Remove-Item -LiteralPath $zip -Force
}

function Invoke-Tool([string]$exe, [string[]]$toolArgs, [string]$cwd, [scriptblock]$onLine) {
  Write-Log "> $exe $($toolArgs -join ' ')"
  $ErrorActionPreference = 'Continue' # what a tool writes to stderr is not a failure by itself
  $tail = New-Object Collections.Generic.Queue[string]
  Push-Location -LiteralPath $cwd
  try {
    & $exe @toolArgs 2>&1 | ForEach-Object {
      $line = [string]$_
      Write-Log $line
      $tail.Enqueue($line); if ($tail.Count -gt 8) { [void]$tail.Dequeue() }
      if ($onLine) { & $onLine $line }
    }
    $code = $LASTEXITCODE
  } finally { Pop-Location }
  if ($code -ne 0) {
    foreach ($line in $tail) { [Console]::Out.WriteLine($line) }
    throw "$(Split-Path -Leaf $exe) failed (code $code). Details are in $log"
  }
}

function Install-File([string]$from, [string]$to) {
  try { Copy-Item -LiteralPath $from -Destination $to -Force }
  catch { throw "Could not replace $to. Close the game and try again." }
}

try {
  New-Item -ItemType Directory -Force -Path $dir | Out-Null
  $version = [IO.File]::ReadAllText((Join-Path $src 'VERSION')).Trim()
  try { [IO.File]::WriteAllText($log, '') } catch { throw "Cannot write to $dir. Move the game to a folder of your own." }
  Say "BikerMiceRecomp $version"
  if (-not [Environment]::Is64BitOperatingSystem) { throw 'A 64-bit Windows is required.' }

  # ---- the player's dump
  $kept = @('usa', 'eur' | ForEach-Object { Join-Path $romDir "$_.sfc" } | Where-Object { Test-Path -LiteralPath $_ })
  if (-not $game -and $kept.Count) { $game = $kept[0]; Say "Using the dump from the last build: $game" }
  if (-not $game -and $interactive) {
    Say 'Choose your Biker Mice from Mars cartridge dump (SNES, USA or Europe) in the window that opens.'
    Add-Type -AssemblyName System.Windows.Forms
    $dialog = New-Object Windows.Forms.OpenFileDialog
    $dialog.Title = 'Your Biker Mice from Mars dump (SNES, USA or Europe)'
    $dialog.Filter = 'SNES dumps (*.sfc;*.smc;*.zip)|*.sfc;*.smc;*.zip|All files (*.*)|*.*'
    $owner = New-Object Windows.Forms.Form -Property @{ TopMost = $true }
    if ($dialog.ShowDialog($owner) -ne 'OK') { throw 'No file was chosen.' }
    $game = $dialog.FileName
  }
  if (-not $game) { throw 'No cartridge dump was given.' }
  try { $rom = Read-Rom $game } catch {
    if (-not $interactive) { [Console]::Out.WriteLine("wrong-input game $($_.Exception.Message)") }
    throw
  }
  $regionName = if ($rom.region -eq 'usa') { 'USA' } else { 'Europe' }
  Say "Verified $regionName ROM (SHA-1)"
  $buildLabel = "Building v$version for $regionName"

  # ---- tools
  $missing = @($DOWNLOADS.Keys | Where-Object { -not (Test-ToolCache $_) })
  $needed = if ($missing.Count) { 2GB } else { 300MB }
  $free = try { (New-Object IO.DriveInfo ([IO.Path]::GetPathRoot($dir))).AvailableFreeSpace } catch { $needed }
  if ($free -lt $needed) { throw ('Not enough disk space: {0} MB are free, {1} MB are needed.' -f [int]($free / 1MB), [int]($needed / 1MB)) }
  New-Item -ItemType Directory -Force -Path $tools | Out-Null
  $total = ($DOWNLOADS.Values | ForEach-Object { $_.size } | Measure-Object -Sum).Sum
  $at = 0.0
  foreach ($key in $DOWNLOADS.Keys) {
    $next = $at + 0.7 * $DOWNLOADS[$key].size / $total
    if ($key -in $missing) { Get-Tool $key $at $next }
    $at = $next
  }

  # ---- build, always from scratch: it is quick, and a moved folder cannot break it
  if (Test-Path -LiteralPath $work) { Remove-Item -LiteralPath $work -Recurse -Force }
  New-Item -ItemType Directory -Force -Path $work | Out-Null
  $image = Join-Path $work "$($rom.region).sfc"
  [IO.File]::WriteAllBytes($image, $rom.bytes)
  foreach ($name in 'CC', 'CFLAGS', 'CPPFLAGS', 'LDFLAGS', 'RC', 'RCFLAGS', 'INCLUDE', 'LIB', 'CPATH', 'C_INCLUDE_PATH', 'LIBRARY_PATH', 'PYTHONHOME', 'PYTHONPATH', 'CMAKE_GENERATOR', 'CMAKE_TOOLCHAIN_FILE', 'CMAKE_PREFIX_PATH') {
    [Environment]::SetEnvironmentVariable($name, $null, 'Process')
  }
  $bin = Join-Path $tools 'compiler\bin'
  $env:PATH = "$bin;$env:SystemRoot\System32;$env:SystemRoot"
  $sdl = Join-Path $tools 'sdl\x86_64-w64-mingw32'
  $cmake = Join-Path $tools 'cmake\bin\cmake.exe'
  $define = [ordered]@{
    CMAKE_BUILD_TYPE = 'Release'
    CMAKE_MAKE_PROGRAM = Join-Path $tools 'ninja\ninja.exe'
    CMAKE_C_COMPILER = Join-Path $bin 'x86_64-w64-mingw32-clang.exe'
    CMAKE_RC_COMPILER = Join-Path $bin 'x86_64-w64-mingw32-windres.exe'
    Python3_EXECUTABLE = Join-Path $tools 'python\python.exe'
    SDL2_DIR = Join-Path $sdl 'lib\cmake\SDL2'
    ROM_USA = $(if ($rom.region -eq 'usa') { $image } else { 'none' })
    ROM_EUR = $(if ($rom.region -eq 'eur') { $image } else { 'none' })
  }
  Show-Progress 0.72 "Verified $regionName ROM. Preparing v$version"
  $build = Join-Path $work 'build'
  Invoke-Tool $cmake (@('-G', 'Ninja', '-S', $src, '-B', $build) + @($define.Keys | ForEach-Object { "-D$_=$($define[$_].Replace('\', '/'))" })) $work
  Show-Progress 0.75 $buildLabel
  Invoke-Tool $cmake @('--build', $build, '--target', 'bikermice') $work {
    param($line)
    if ($line -match '^\[(\d+)/(\d+)\]') { Show-Progress (0.75 + 0.23 * $Matches[1] / $Matches[2]) "$buildLabel ($($Matches[1]) of $($Matches[2]))" }
  }

  # ---- put it in place
  New-Item -ItemType Directory -Force -Path $romDir | Out-Null
  Install-File (Join-Path $build 'bikermice.exe') (Join-Path $gameDir 'bikermice.exe')
  Install-File (Join-Path $sdl 'bin\SDL2.dll') (Join-Path $gameDir 'SDL2.dll')
  Install-File $image (Join-Path $romDir "$($rom.region).sfc")
  $other = Join-Path $romDir "$(if ($rom.region -eq 'usa') { 'eur' } else { 'usa' }).sfc" # this build cannot run it
  if (Test-Path -LiteralPath $other) { Remove-Item -LiteralPath $other -Force }
  Remove-Item -LiteralPath $(if ($delete) { $tools } else { $work }) -Recurse -Force
  Show-Progress 1 "Done. Biker Mice from Mars v$version ($regionName)"

  if ($interactive) {
    $exe = Join-Path $gameDir 'bikermice.exe'
    Say "The game is ready: $exe"
    if ((Read-Host 'Create a desktop shortcut? [y/N]') -match '^\s*[yYsS]') {
      $link = (New-Object -ComObject WScript.Shell).CreateShortcut((Join-Path ([Environment]::GetFolderPath('Desktop')) 'Biker Mice from Mars Recomp.lnk'))
      $link.TargetPath = $exe; $link.WorkingDirectory = $gameDir; $link.Save()
    }
  }
  exit 0
} catch {
  Write-Log ($_ | Out-String)
  Say $_.Exception.Message
  exit 1
}
