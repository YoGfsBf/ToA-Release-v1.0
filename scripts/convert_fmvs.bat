@echo off
setlocal EnableExtensions
title Tales of the Abyss (PS Vita) - Drag-and-Drop FMV Converter

if "%~1"=="" (
    echo ==============================================================
    echo   Tales of the Abyss ^(PS Vita^) - FMV Converter
    echo ==============================================================
    echo.
    echo   Drag and drop your TO7MOV.CVM or SLUS-21386 .ISO file
    echo   directly onto this convert_fmvs.bat file!
    echo.
    echo   Output will be saved to: %~dp0movies\
    echo   Then copy the "movies" folder to ux0:data/toa/movies/ on Vita.
    echo.
    pause
    exit /b 1
)

set "TOA_IN=%~1"
set "TOA_OUT=%~dp0movies"
set "TOA_FFMPEG="

if exist "%~dp0ffmpeg.exe" (
    set "TOA_FFMPEG=%~dp0ffmpeg.exe"
) else (
    for /f "delims=" %%F in ('where ffmpeg 2^>nul') do (
        if not defined TOA_FFMPEG set "TOA_FFMPEG=%%F"
    )
)

if not defined TOA_FFMPEG (
    echo ==============================================================
    echo   ffmpeg was not found on this PC.
    echo ==============================================================
    echo.
    echo   Option 1: Drop ffmpeg.exe into the same folder as this script:
    echo             %~dp0
    echo   Option 2: Install it automatically via winget ^(Gyan.FFmpeg^).
    echo.
    choice /C YN /M "Install ffmpeg automatically with winget now"
    if errorlevel 2 (
        echo.
        echo   Download ffmpeg from https://www.gyan.dev/ffmpeg/builds/
        echo   and place ffmpeg.exe next to convert_fmvs.bat, then try again.
        pause
        exit /b 1
    )
    winget install -e --id Gyan.FFmpeg --accept-source-agreements --accept-package-agreements
    for /f "delims=" %%F in ('where ffmpeg 2^>nul') do (
        if not defined TOA_FFMPEG set "TOA_FFMPEG=%%F"
    )
    if not defined TOA_FFMPEG (
        echo.
        echo   ffmpeg installed! Please close this window and drag your file
        echo   onto convert_fmvs.bat again so Windows picks up the new PATH.
        pause
        exit /b 0
    )
)

set "TOA_SELF=%~f0"
powershell.exe -NoProfile -ExecutionPolicy Bypass -Command "$c = Get-Content -LiteralPath $env:TOA_SELF -Raw; $m = '# === PS_START ==='; $i = $c.LastIndexOf($m); Invoke-Expression $c.Substring($i + $m.Length)"
set "RC=%ERRORLEVEL%"
echo.
if "%RC%"=="0" (
    echo ==============================================================
    echo   ALL DONE!
    echo   Copy the "movies" folder from:
    echo     %TOA_OUT%
    echo   to:
    echo     ux0:data/toa/movies/
    echo   on your PS Vita.
    echo ==============================================================
) else (
    echo [ERROR] Conversion stopped with exit code %RC%.
)
echo.
pause
exit /b %RC%

# === PS_START ===
$ErrorActionPreference = 'Stop'

$inPath  = $env:TOA_IN
$outDir  = $env:TOA_OUT
$ffmpeg  = $env:TOA_FFMPEG
$tmpDir  = Join-Path $env:TEMP 'toa_sfd_extract'

if (-not (Test-Path -LiteralPath $inPath)) {
    throw "Input file not found: $inPath"
}

New-Item -ItemType Directory -Force -Path $outDir | Out-Null
New-Item -ItemType Directory -Force -Path $tmpDir | Out-Null

function Read-Exact([System.IO.FileStream]$fs, [int64]$offset, [int]$count) {
    $fs.Seek($offset, [System.IO.SeekOrigin]::Begin) | Out-Null
    $buf = New-Object byte[] $count
    $got = 0
    while ($got -lt $count) {
        $n = $fs.Read($buf, $got, $count - $got)
        if ($n -le 0) { break }
        $got += $n
    }
    return $buf
}

function Is-CD001([byte[]]$pvd) {
    return ($pvd.Length -ge 6 -and $pvd[1] -eq 0x43 -and $pvd[2] -eq 0x44 -and $pvd[3] -eq 0x30 -and $pvd[4] -eq 0x30 -and $pvd[5] -eq 0x31)
}

$fs = [System.IO.File]::OpenRead($inPath)
try {
    [int64]$cvmBase = -1
    $pvdCvm = Read-Exact $fs 0x9800 2048
    if (Is-CD001 $pvdCvm) {
        $cvmBase = 0
        Write-Host "[fmv] Detected TO7MOV.CVM input: $(Split-Path -Leaf $inPath)"
    } else {
        $pvdIso = Read-Exact $fs 0x8000 2048
        if (Is-CD001 $pvdIso) {
            Write-Host "[fmv] Detected PS2 ISO input: $(Split-Path -Leaf $inPath) - locating TO7MOV.CVM..."
            [int64]$isoRootLba = [BitConverter]::ToUInt32($pvdIso, 158)
            [int]$isoRootLen   = [BitConverter]::ToUInt32($pvdIso, 166)
            $isoDir = Read-Exact $fs ($isoRootLba * 2048) $isoRootLen
            $off = 0
            while ($off -lt $isoRootLen) {
                $recLen = $isoDir[$off]
                if ($recLen -eq 0) {
                    $off = ([math]::Floor($off / 2048) + 1) * 2048
                    continue
                }
                $lba   = [int64][BitConverter]::ToUInt32($isoDir, $off + 2)
                $flags = $isoDir[$off + 25]
                $nlen  = $isoDir[$off + 32]
                $name  = [System.Text.Encoding]::ASCII.GetString($isoDir, $off + 33, $nlen)
                if (($flags -band 2) -eq 0 -and $name.ToUpper().StartsWith('TO7MOV.CVM')) {
                    $cvmBase = $lba * 2048
                    break
                }
                $off += $recLen
            }
            if ($cvmBase -lt 0) {
                throw "TO7MOV.CVM was not found inside this ISO. Make sure it is a North American Tales of the Abyss (SLUS-21386) ISO."
            }
            $pvdCvm = Read-Exact $fs ($cvmBase + 0x9800) 2048
            if (-not (Is-CD001 $pvdCvm)) {
                throw "Found TO7MOV.CVM in ISO, but its CVM header is invalid."
            }
        } else {
            throw "Unrecognized file format. Please drag and drop TO7MOV.CVM or your Tales of the Abyss .ISO."
        }
    }

    [int64]$rootLba = [BitConverter]::ToUInt32($pvdCvm, 158)
    [int]$rootLen   = [BitConverter]::ToUInt32($pvdCvm, 166)
    $dirBytes = Read-Exact $fs ($cvmBase + 0x1800 + $rootLba * 2048) $rootLen

    $entries = @()
    $off = 0
    while ($off -lt $rootLen) {
        $recLen = $dirBytes[$off]
        if ($recLen -eq 0) {
            $off = ([math]::Floor($off / 2048) + 1) * 2048
            continue
        }
        $lba   = [int64][BitConverter]::ToUInt32($dirBytes, $off + 2)
        $sz    = [int64][BitConverter]::ToUInt32($dirBytes, $off + 10)
        $flags = $dirBytes[$off + 25]
        $nlen  = $dirBytes[$off + 32]
        $name  = [System.Text.Encoding]::ASCII.GetString($dirBytes, $off + 33, $nlen)
        if ($nlen -gt 1 -and ($flags -band 2) -eq 0 -and $name.ToUpper().Contains('.SFD')) {
            $clean = ($name -split ';')[0]
            $stem  = [System.IO.Path]::GetFileNameWithoutExtension($clean).ToUpper()
            $entries += [PSCustomObject]@{
                Stem   = $stem
                Offset = $cvmBase + 0x1800 + $lba * 2048
                Size   = $sz
            }
        }
        $off += $recLen
    }

    Write-Host "[fmv] Found $($entries.Count) movie(s). Output folder: $outDir"
    $buf = New-Object byte[] (4 * 1024 * 1024)
    $idx = 0
    foreach ($e in $entries) {
        $idx++
        $mp4 = Join-Path $outDir "$($e.Stem).mp4"
        if ((Test-Path -LiteralPath $mp4) -and ((Get-Item -LiteralPath $mp4).Length -gt 10000)) {
            $kb = [math]::Floor((Get-Item -LiteralPath $mp4).Length / 1024)
            Write-Host "  [$idx/$($entries.Count)] $($e.Stem).mp4 already exists ($kb KB), skipping"
            continue
        }
        $sfd = Join-Path $tmpDir "$($e.Stem).sfd"
        $mb  = [math]::Round($e.Size / 1048576.0, 1)
        Write-Host "  [$idx/$($entries.Count)] Extracting $($e.Stem).SFD ($mb MB)..."
        $fs.Seek($e.Offset, [System.IO.SeekOrigin]::Begin) | Out-Null
        $outFs = [System.IO.File]::Create($sfd)
        try {
            [int64]$rem = $e.Size
            while ($rem -gt 0) {
                $take = [int][math]::Min($rem, [int64]$buf.Length)
                $got  = $fs.Read($buf, 0, $take)
                if ($got -le 0) { break }
                $outFs.Write($buf, 0, $got)
                $rem -= $got
            }
        } finally {
            $outFs.Dispose()
        }

        Write-Host "  [$idx/$($entries.Count)] Transcoding $($e.Stem).mp4 (Vita H.264 Main@L3.1 + AAC 48kHz)..."
        $ffArgs = @(
            '-y', '-v', 'warning',
            '-i', $sfd,
            '-map', '0:v:0', '-map', '0:a:0?',
            '-c:v', 'libx264', '-profile:v', 'main', '-level:v', '3.1',
            '-pix_fmt', 'yuv420p',
            '-vf', 'scale=trunc(iw/16)*16:trunc(ih/16)*16',
            '-crf', '20', '-maxrate', '3500k', '-bufsize', '7000k',
            '-c:a', 'aac', '-ar', '48000', '-ac', '2', '-b:a', '128k',
            '-movflags', '+faststart',
            $mp4
        )
        & $ffmpeg @ffArgs
        if ($LASTEXITCODE -ne 0) {
            throw "ffmpeg failed on $($e.Stem).SFD (exit code $LASTEXITCODE)"
        }
        Remove-Item -LiteralPath $sfd -Force -ErrorAction SilentlyContinue
        $outMb = [math]::Round((Get-Item -LiteralPath $mp4).Length / 1048576.0, 1)
        Write-Host "    -> Done: $($e.Stem).mp4 ($outMb MB)"
    }
} finally {
    $fs.Dispose()
}
