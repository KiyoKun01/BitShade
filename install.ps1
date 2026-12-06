# BITSHADE one-shot installer for Windows (x64)
# Usage:
#   irm https://raw.githubusercontent.com/KiyoKun01/BitShade/main/install.ps1 | iex
param(
    [string]$Version = $env:BITSHADE_VERSION,
    [string]$InstallDir = $env:BITSHADE_INSTALL_DIR,
    [string]$LocalArchive = $env:BITSHADE_LOCAL_ARCHIVE,
    [switch]$SkipPath = ($env:BITSHADE_SKIP_PATH -eq "1"),
    [switch]$SkipDeps = ($env:BITSHADE_SKIP_DEPS -eq "1")
)

$ErrorActionPreference = "Stop"
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

if (-not [Environment]::Is64BitOperatingSystem) {
    throw "BITSHADE prebuilt Windows binaries require 64-bit Windows (x64)."
}

if ([string]::IsNullOrWhiteSpace($InstallDir)) {
    $InstallDir = Join-Path $env:LOCALAPPDATA "BitShade\bin"
}

$Repo = "KiyoKun01/BitShade"
$FallbackVersion = "2.1.2"
$Headers = @{ "User-Agent" = "BitShade-Installer" }

function Refresh-ProcessPath {
    $machinePath = [Environment]::GetEnvironmentVariable("Path", "Machine")
    $userPath = [Environment]::GetEnvironmentVariable("Path", "User")
    $combined = @($machinePath, $userPath, $env:PATH) | Where-Object { -not [string]::IsNullOrWhiteSpace($_) }
    $env:PATH = ($combined -join ";")
}

function Find-MediaTool {
    param([string]$ToolName)

    $cmd = Get-Command "$ToolName.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($cmd -and (Test-Path $cmd.Source)) {
        return $cmd.Source
    }

    $candidates = @(
        (Join-Path $InstallDir "$ToolName.exe"),
        (Join-Path $env:LOCALAPPDATA "BitShade\bin\$ToolName.exe"),
        (Join-Path $env:LOCALAPPDATA "Microsoft\WinGet\Links\$ToolName.exe"),
        (Join-Path $env:USERPROFILE "scoop\apps\ffmpeg\current\bin\$ToolName.exe"),
        (Join-Path $env:USERPROFILE "scoop\shims\$ToolName.exe"),
        (Join-Path $env:ProgramData "chocolatey\bin\$ToolName.exe"),
        "C:\ffmpeg\bin\$ToolName.exe",
        "C:\Program Files\ffmpeg\bin\$ToolName.exe"
    )
    foreach ($p in $candidates) {
        if (-not [string]::IsNullOrWhiteSpace($p) -and (Test-Path $p)) {
            return $p
        }
    }

    $wingetRoot = Join-Path $env:LOCALAPPDATA "Microsoft\WinGet\Packages"
    if (Test-Path $wingetRoot) {
        $match = Get-ChildItem -Path $wingetRoot -Filter "$ToolName.exe" -Recurse -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($match) {
            return $match.FullName
        }
    }

    return $null
}

function Install-FFmpegDirectZip {
    param([string]$TargetDir, [string]$WorkDir)

    $ffUrl = "https://www.gyan.dev/ffmpeg/builds/ffmpeg-release-essentials.zip"
    $ffZip = Join-Path $WorkDir "ffmpeg-essentials.zip"
    $ffExtract = Join-Path $WorkDir "ffmpeg-extract"

    Write-Host "[*] Downloading standalone FFmpeg & FFprobe from gyan.dev..." -ForegroundColor Cyan
    Invoke-WebRequest -Uri $ffUrl -OutFile $ffZip -Headers $Headers -UseBasicParsing
    New-Item -ItemType Directory -Force -Path $TargetDir | Out-Null
    Expand-Archive -Path $ffZip -DestinationPath $ffExtract -Force

    foreach ($binName in @("ffmpeg.exe", "ffprobe.exe")) {
        $found = Get-ChildItem -Path $ffExtract -Filter $binName -Recurse -File | Select-Object -First 1
        if (-not $found) {
            throw "Downloaded archive did not contain $binName."
        }
        Copy-Item -Path $found.FullName -Destination (Join-Path $TargetDir $binName) -Force
    }
}

function Ensure-FFmpegDependencies {
    param([string]$TargetDir, [string]$WorkDir)

    $ffmpeg = Find-MediaTool -ToolName "ffmpeg"
    $ffprobe = Find-MediaTool -ToolName "ffprobe"
    if ($ffmpeg -and $ffprobe) {
        Write-Host "[+] FFmpeg found: $ffmpeg" -ForegroundColor Green
        return
    }

    Write-Host "[*] FFmpeg/FFprobe not found. Installing dependencies automatically..." -ForegroundColor Yellow

    if (Get-Command "winget" -ErrorAction SilentlyContinue) {
        Write-Host "[*] Trying winget (Gyan.FFmpeg)..." -ForegroundColor Cyan
        & winget install --id Gyan.FFmpeg -e --accept-package-agreements --accept-source-agreements --silent | Out-Null
        Refresh-ProcessPath
    } elseif (Get-Command "scoop" -ErrorAction SilentlyContinue) {
        Write-Host "[*] Trying scoop (ffmpeg)..." -ForegroundColor Cyan
        & scoop install ffmpeg
        Refresh-ProcessPath
    } elseif (Get-Command "choco" -ErrorAction SilentlyContinue) {
        Write-Host "[*] Trying chocolatey (ffmpeg)..." -ForegroundColor Cyan
        & choco install ffmpeg -y
        Refresh-ProcessPath
    }

    $ffmpeg = Find-MediaTool -ToolName "ffmpeg"
    $ffprobe = Find-MediaTool -ToolName "ffprobe"
    if (-not ($ffmpeg -and $ffprobe)) {
        Install-FFmpegDirectZip -TargetDir $TargetDir -WorkDir $WorkDir
        $ffmpeg = Find-MediaTool -ToolName "ffmpeg"
        $ffprobe = Find-MediaTool -ToolName "ffprobe"
    }

    if (-not ($ffmpeg -and $ffprobe)) {
        throw "Failed to install FFmpeg/FFprobe automatically."
    }
    Write-Host "[+] FFmpeg ready: $ffmpeg" -ForegroundColor Green
}

function Add-ToUserPath {
    param([string]$Dir)

    $currentUserPath = [Environment]::GetEnvironmentVariable("Path", "User")
    $entries = @()
    if (-not [string]::IsNullOrWhiteSpace($currentUserPath)) {
        $entries = $currentUserPath -split ";" | Where-Object { -not [string]::IsNullOrWhiteSpace($_) }
    }

    $normalizedTarget = $Dir.TrimEnd("\")
    $alreadyPresent = $false
    foreach ($e in $entries) {
        if ($e.TrimEnd("\").Equals($normalizedTarget, [StringComparison]::OrdinalIgnoreCase)) {
            $alreadyPresent = $true
            break
        }
    }

    if (-not $alreadyPresent) {
        $newPath = (@($Dir) + $entries) -join ";"
        [Environment]::SetEnvironmentVariable("Path", $newPath, "User")
        Write-Host "[+] Added '$Dir' to your User PATH." -ForegroundColor Green
    }

    if (-not (($env:PATH -split ";") | Where-Object { $_.TrimEnd("\").Equals($normalizedTarget, [StringComparison]::OrdinalIgnoreCase) })) {
        $env:PATH = "$Dir;$env:PATH"
    }
}

$tmpDir = Join-Path ([IO.Path]::GetTempPath()) ("bitshade-install-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Force -Path $tmpDir | Out-Null

try {
    Write-Host "=========================================================" -ForegroundColor Cyan
    Write-Host " BITSHADE - One-Shot Windows Installer" -ForegroundColor Cyan
    Write-Host "=========================================================" -ForegroundColor Cyan

    if (-not $SkipDeps) {
        Ensure-FFmpegDependencies -TargetDir $InstallDir -WorkDir $tmpDir
    }

    New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null
    $zipPath = Join-Path $tmpDir "bitshade-windows-x64.zip"

    if (-not [string]::IsNullOrWhiteSpace($LocalArchive)) {
        if (-not (Test-Path $LocalArchive)) {
            throw "LocalArchive not found: $LocalArchive"
        }
        Copy-Item -Path $LocalArchive -Destination $zipPath -Force
        Write-Host "[*] Installing BITSHADE from local archive: $LocalArchive" -ForegroundColor Cyan
    } else {
        $downloadUrl = $null
        $checksumUrl = $null

        if ([string]::IsNullOrWhiteSpace($Version)) {
            try {
                $release = Invoke-RestMethod -Uri "https://api.github.com/repos/$Repo/releases/latest" -Headers $Headers -UseBasicParsing
                $asset = $release.assets | Where-Object { $_.name -match "windows-x64\.zip$" } | Select-Object -First 1
                if ($asset) {
                    $downloadUrl = $asset.browser_download_url
                }
                $sumAsset = $release.assets | Where-Object { $_.name -eq "SHA256SUMS.txt" } | Select-Object -First 1
                if ($sumAsset) {
                    $checksumUrl = $sumAsset.browser_download_url
                }
            } catch {
                Write-Host "[*] GitHub API lookup unavailable; falling back to v$FallbackVersion." -ForegroundColor Yellow
            }
        }

        if (-not $downloadUrl) {
            $ver = if ([string]::IsNullOrWhiteSpace($Version)) { $FallbackVersion } else { $Version.TrimStart("v") }
            $downloadUrl = "https://github.com/$Repo/releases/download/v$ver/bitshade-$ver-windows-x64.zip"
        }

        Write-Host "[*] Downloading BITSHADE from $downloadUrl..." -ForegroundColor Cyan
        Invoke-WebRequest -Uri $downloadUrl -OutFile $zipPath -Headers $Headers -UseBasicParsing

        if ($checksumUrl) {
            try {
                $sumText = (Invoke-WebRequest -Uri $checksumUrl -Headers $Headers -UseBasicParsing).Content
                $zipFileName = [IO.Path]::GetFileName(($downloadUrl -split "\?")[0])
                $expectedLine = ($sumText -split "`n") | Where-Object { $_ -match ([regex]::Escape($zipFileName)) } | Select-Object -First 1
                if ($expectedLine -match "^([0-9a-fA-F]{64})\s+") {
                    $expectedHash = $matches[1].ToLowerInvariant()
                    $actualHash = (Get-FileHash -Path $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
                    if ($expectedHash -ne $actualHash) {
                        throw "SHA256 checksum mismatch for $zipFileName (expected $expectedHash, got $actualHash)."
                    }
                    Write-Host "[+] SHA256 checksum verified." -ForegroundColor Green
                }
            } catch {
                if ($_.Exception.Message -match "checksum mismatch") { throw }
            }
        }
    }

    $extractDir = Join-Path $tmpDir "bitshade-extract"
    Expand-Archive -Path $zipPath -DestinationPath $extractDir -Force
    $exeFile = Get-ChildItem -Path $extractDir -Filter "bitshade.exe" -Recurse -File | Select-Object -First 1
    if (-not $exeFile) {
        throw "bitshade.exe was not found inside the downloaded archive."
    }

    $destExe = Join-Path $InstallDir "bitshade.exe"
    Copy-Item -Path $exeFile.FullName -Destination $destExe -Force

    if (-not $SkipPath) {
        Add-ToUserPath -Dir $InstallDir
    }

    $verOut = & $destExe --version
    if ($LASTEXITCODE -ne 0) {
        throw "bitshade.exe verification failed with exit code $LASTEXITCODE."
    }

    Write-Host ""
    Write-Host "[+] Installed successfully:" -ForegroundColor Green
    $verOut | ForEach-Object { Write-Host "    $_" }
    Write-Host "    Binary: $destExe"
    Write-Host ""
    Write-Host "Run: bitshade <video_file_or_url>" -ForegroundColor Cyan

    if (-not (Get-Command "wt.exe" -ErrorAction SilentlyContinue)) {
        Write-Host "[!] Tip: Legacy conhost.exe lacks Sixel graphics. Install Windows Terminal for full Sixel playback:" -ForegroundColor Yellow
        Write-Host "    winget install --id Microsoft.WindowsTerminal -e"
    }
} finally {
    if (Test-Path $tmpDir) {
        Remove-Item -Path $tmpDir -Recurse -Force -ErrorAction SilentlyContinue
    }
}
