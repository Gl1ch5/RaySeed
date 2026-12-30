param(
    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$RawArgs
)
$ErrorActionPreference = "Stop"

$RootDir = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$ProjectDir = ""
$OutputDir = ""
$MakeZip = $false
$IncludeOptionalSdk = $false

foreach ($a in $RawArgs) {
    if ($a -eq "--zip" -or $a -eq "-Zip" -or $a -eq "/zip") {
        $MakeZip = $true
    } elseif ($a -eq "--include-optional-sdk" -or $a -eq "-IncludeOptionalSdk") {
        $IncludeOptionalSdk = $true
    } elseif (-not $ProjectDir) {
        $ProjectDir = $a
    } elseif (-not $OutputDir) {
        $OutputDir = $a
    }
}
if (-not $ProjectDir) { $ProjectDir = "project\noclip_starter" }
$ProjectAbs = if ([System.IO.Path]::IsPathRooted($ProjectDir)) { $ProjectDir } else { Join-Path $RootDir $ProjectDir }
if (-not (Test-Path $ProjectAbs)) {
    Write-Error "[RaySeed Export] Project directory not found: $ProjectAbs"
    exit 1
}

# 1. Read game.json
$GameName = Split-Path -Leaf $ProjectAbs
$WindowTitle = $GameName
$GameVersion = "1.0.0"
$SceneRel = "scene.json"
$IconRel = ""
$GameJsonPath = Join-Path $ProjectAbs "game.json"
if (Test-Path $GameJsonPath) {
    $gj = Get-Content -Raw -Path $GameJsonPath | ConvertFrom-Json
    if ($gj.name)        { $GameName = [string]$gj.name }
    if ($gj.windowTitle) { $WindowTitle = [string]$gj.windowTitle }
    if ($gj.version)     { $GameVersion = [string]$gj.version }
    if ($gj.scene)       { $SceneRel = [string]$gj.scene }
    if ($gj.icon)        { $IconRel = [string]$gj.icon }
}
$SafeName = ($GameName -replace '[^A-Za-z0-9_\-]', '_')
if (-not $SafeName) { $SafeName = "RaySeedGame" }
if (-not $OutputDir) { $OutputDir = Join-Path $RootDir "dist\$SafeName" }
else { $OutputDir = if ([System.IO.Path]::IsPathRooted($OutputDir)) { $OutputDir } else { Join-Path $RootDir $OutputDir } }

$ExportBuildDir = Join-Path $RootDir "engine\build\export"
New-Item -ItemType Directory -Force -Path $ExportBuildDir | Out-Null
New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null

# 2. Resolve or convert icon (.png -> multi-size .ico 16/32/48/256)
function Convert-PngToIco([string]$PngPath, [string]$IcoOut) {
    Add-Type -AssemblyName System.Drawing
    $src = [System.Drawing.Image]::FromFile($PngPath)
    $sizes = @(16, 32, 48, 256)
    $pngBlobs = @()
    foreach ($sz in $sizes) {
        $bmp = New-Object System.Drawing.Bitmap($sz, $sz, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
        $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
        $g.DrawImage($src, 0, 0, $sz, $sz)
        $g.Dispose()
        $ms = New-Object System.IO.MemoryStream
        $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
        $pngBlobs += ,($ms.ToArray())
        $ms.Dispose()
        $bmp.Dispose()
    }
    $src.Dispose()

    $fs = [System.IO.File]::Open($IcoOut, [System.IO.FileMode]::Create)
    $bw = New-Object System.IO.BinaryWriter($fs)
    $bw.Write([UInt16]0)             # reserved
    $bw.Write([UInt16]1)             # type = ICO
    $bw.Write([UInt16]$sizes.Count)  # count
    $offset = 6 + 16 * $sizes.Count
    for ($i = 0; $i -lt $sizes.Count; $i++) {
        $sz = $sizes[$i]
        $blob = $pngBlobs[$i]
        $bw.Write([byte]($(if ($sz -eq 256) { 0 } else { $sz })))
        $bw.Write([byte]($(if ($sz -eq 256) { 0 } else { $sz })))
        $bw.Write([byte]0)
        $bw.Write([byte]0)
        $bw.Write([UInt16]1)
        $bw.Write([UInt16]32)
        $bw.Write([UInt32]$blob.Length)
        $bw.Write([UInt32]$offset)
        $offset += $blob.Length
    }
    foreach ($blob in $pngBlobs) { $bw.Write($blob) }
    $bw.Close()
    $fs.Close()
}

$IconSource = ""
if ($IconRel) {
    $cand = Join-Path $ProjectAbs $IconRel
    if (Test-Path $cand) { $IconSource = $cand }
}
if (-not $IconSource -and (Test-Path (Join-Path $ProjectAbs "icon.ico"))) {
    $IconSource = Join-Path $ProjectAbs "icon.ico"
}
if (-not $IconSource -and (Test-Path (Join-Path $ProjectAbs "icon.png"))) {
    $IconSource = Join-Path $ProjectAbs "icon.png"
}
if (-not $IconSource) {
    $IconSource = Join-Path $RootDir "engine\assets\rayseed.ico"
}

$FinalIco = Join-Path $ExportBuildDir "game.ico"
if ($IconSource -match '\.png$' -and (Test-Path $IconSource)) {
    Write-Host "[RaySeed Export] Converting PNG icon to multi-size .ico: $IconSource"
    Convert-PngToIco $IconSource $FinalIco
} elseif (Test-Path $IconSource) {
    Copy-Item -Force $IconSource $FinalIco
} else {
    $FinalIco = ""
}

# 3. Generate game_icon.rc
$vParts = ($GameVersion -split '\.') | ForEach-Object { if ($_ -match '^\d+$') { [int]$_ } else { 0 } }
while ($vParts.Count -lt 4) { $vParts += 0 }
$vComma = "$($vParts[0]),$($vParts[1]),$($vParts[2]),$($vParts[3])"
$rcPath = Join-Path $ExportBuildDir "game_icon.rc"
$rcLines = @()
if ($FinalIco) {
    $icoEsc = $FinalIco.Replace('\', '\\')
    $rcLines += "1 ICON `"$icoEsc`""
}
$rcLines += @"
1 VERSIONINFO
FILEVERSION $vComma
PRODUCTVERSION $vComma
FILEOS 0x40004
FILETYPE 0x1
BEGIN
  BLOCK "StringFileInfo"
  BEGIN
    BLOCK "040904B0"
    BEGIN
      VALUE "FileDescription", "$WindowTitle"
      VALUE "ProductName", "$GameName"
      VALUE "FileVersion", "$GameVersion"
      VALUE "ProductVersion", "$GameVersion"
    END
  END
  BLOCK "VarFileInfo"
  BEGIN
    VALUE "Translation", 0x0409, 1200
  END
END
"@
[System.IO.File]::WriteAllText($rcPath, ($rcLines -join "`r`n") + "`r`n", [System.Text.Encoding]::ASCII)

# 4. Scan addons & compile shaders
$Glsl = Join-Path $RootDir "engine\tools\glslang.exe"
if (-not (Test-Path $Glsl)) {
    $cmd = Get-Command glslang, glslangValidator -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($cmd) { $Glsl = $cmd.Source }
}
& (Join-Path $RootDir "engine\tools\scan_addons.ps1") -RootDir $RootDir -Glslang $Glsl
if ($LASTEXITCODE -ne 0) { exit 1 }

# 5. Locate Zig C++ (preferred) or MSVC
$Zig = Join-Path $RootDir "engine\tools\zig\zig.exe"
if (-not (Test-Path $Zig)) {
    $zCmd = Get-Command zig -ErrorAction SilentlyContinue
    if ($zCmd) { $Zig = $zCmd.Source } else { $Zig = "" }
}

$ResObj = ""
if ($Zig) {
    $ResFile = Join-Path $ExportBuildDir "game_icon.res"
    Write-Host "[RaySeed Export] Compiling Windows resource (.rc -> .res) with zig rc..."
    & $Zig rc $rcPath $ResFile
    if ($LASTEXITCODE -eq 0 -and (Test-Path $ResFile)) { $ResObj = $ResFile }

    $Defs = @("-std=c++17", "-O2", "-DNDEBUG", "-DNOMINMAX", "-DRAYSEED_SHIPPING", "-DRAYSEED_ENABLE_STREAMLINE", "-DVK_USE_PLATFORM_WIN32_KHR", "-D_CRT_SECURE_NO_WARNINGS", "-DRAYSEED_GAME_TITLE=`"$WindowTitle`"")
    $Incs = @("-Iengine/src", "-Iengine/include", "-Iengine/external", "-Iengine/external/vulkan_include", "-Iengine/external/streamline/include")
    $NrdLib = ""
    foreach ($cand in @("engine\external\nrd\_Bin\Release\NRD.lib", "engine\external\nrd\build\Release\NRD.lib", "engine\external\nrd\_Bin\NRD.lib")) {
        if (Test-Path (Join-Path $RootDir $cand)) { $NrdLib = (Join-Path $RootDir $cand); break }
    }
    if ($NrdLib -and (Test-Path (Join-Path $RootDir "engine\external\nrd\Include\NRD.h"))) {
        $Defs += "-DRAYSEED_ENABLE_NRD"
        $Incs += "-Iengine/external/nrd/Include"
    }

    Push-Location $RootDir
    $AddonObjs = @()
    $SrcList = Join-Path $RootDir "engine\build\addons_sources.txt"
    if (Test-Path $SrcList) {
        foreach ($line in (Get-Content $SrcList)) {
            if (-not $line.Trim()) { continue }
            $parts = $line -split '\|', 2
            $aid = $parts[0]; $asrc = $parts[1]
            $astem = [System.IO.Path]::GetFileNameWithoutExtension($asrc)
            $aoutDir = Join-Path $RootDir "engine\build\addons\$aid"
            New-Item -ItemType Directory -Force -Path $aoutDir | Out-Null
            $aobj = Join-Path $aoutDir "${astem}_ship.o"
            Write-Host "  [Addon Shipping] $aid/$astem.cpp"
            & $Zig c++ @Defs -Iengine/include -Iengine/external/vulkan_include -c $asrc -o $aobj
            if ($LASTEXITCODE -ne 0) { Pop-Location; exit 1 }
            $AddonObjs += $aobj
        }
    }
    $MainObj = Join-Path $ExportBuildDir "main_ship.o"
    Write-Host "  [Shipping Build] engine/src/main.cpp -> $SafeName.exe"
    & $Zig c++ @Defs @Incs -c "engine/src/main.cpp" -o $MainObj
    if ($LASTEXITCODE -ne 0) { Pop-Location; exit 1 }

    $ExeOut = Join-Path $OutputDir "$SafeName.exe"
    $LinkArgs = @("c++", "-O2", $MainObj) + $AddonObjs
    if ($ResObj) { $LinkArgs += $ResObj }
    if ($NrdLib) { $LinkArgs += $NrdLib }
    $LinkArgs += @("-o", $ExeOut, "-mwindows", "-luser32", "-lgdi32", "-lws2_32", "-ladvapi32", "-lole32", "-lshell32", "-limm32", "-ldwmapi")
    & $Zig @LinkArgs
    if ($LASTEXITCODE -ne 0) { Pop-Location; exit 1 }
    Pop-Location
} else {
    Write-Error "[RaySeed Export] Zig C++ not found. Run Build.bat once to install portable Zig C++."
    exit 1
}

# 6. Copy ONLY runtime files to dist/<name>/ (no src, external, tools, build/obj, docs, recipes, .git)
Write-Host "[RaySeed Export] Packaging runtime assets into $OutputDir..."
$BinDir = Join-Path $RootDir "engine\bin"
$BaseDlls = @(
    "sl.interposer.dll", "sl.common.dll", "sl.dlss.dll", "sl.dlss_d.dll",
    "sl.reflex.dll", "sl.pcl.dll", "NvLowLatencyVk.dll",
    "nvngx_dlss.dll", "nvngx_dlssd.dll", "NRD.dll"
)
$OptionalDllPatterns = @(
    "amd_fidelityfx_*.dll", "libxess*.dll", "libxell.dll", "sl.dlss_g.dll", "nvngx_dlssg.dll",
    "MFGUnlocker.dll", "sl.latewarp.dll", "nvngx_latewarp.dll"
)
if (Test-Path $BinDir) {
    foreach ($dll in $BaseDlls) {
        $src = Join-Path $BinDir $dll
        if (Test-Path $src) { Copy-Item -Force $src $OutputDir }
    }
    $optCopied = @()
    foreach ($pat in $OptionalDllPatterns) {
        Get-ChildItem -Path $BinDir -Filter $pat -ErrorAction SilentlyContinue | ForEach-Object {
            Copy-Item -Force $_.FullName $OutputDir
            $optCopied += $_.Name
        }
    }
    if ($optCopied.Count -gt 0) {
        Write-Host "[RaySeed Export] Bundled optional SDK DLLs: $($optCopied -join ', ')"
    } elseif ($IncludeOptionalSdk) {
        Write-Host "[RaySeed Export] Note: -IncludeOptionalSdk specified, but no optional FSR/XeSS/DLSS-G/Latewarp DLLs found in engine\bin\"
    }
}
foreach ($nrdDll in @("engine\external\nrd\_Bin\Release\NRD.dll", "engine\external\nrd\build\Release\NRD.dll")) {
    $srcNrdDll = Join-Path $RootDir $nrdDll
    if ((Test-Path $srcNrdDll) -and (-not (Test-Path (Join-Path $OutputDir "NRD.dll")))) {
        Copy-Item -Force $srcNrdDll (Join-Path $OutputDir "NRD.dll")
        break
    }
}

$DstShaders = Join-Path $OutputDir "engine\shaders"
$DstShadersRt = Join-Path $DstShaders "rt"
New-Item -ItemType Directory -Force -Path $DstShadersRt | Out-Null
Get-ChildItem -Path (Join-Path $RootDir "engine\shaders") -Filter "*.spv" | Copy-Item -Destination $DstShaders -Force
if (Test-Path (Join-Path $RootDir "engine\shaders\rt")) {
    Get-ChildItem -Path (Join-Path $RootDir "engine\shaders\rt") -Filter "*.spv" | Copy-Item -Destination $DstShadersRt -Force
}

# Enabled addon shaders
$AddonsBuildRoot = Join-Path $RootDir "engine\build\addons"
if (Test-Path $AddonsBuildRoot) {
    Get-ChildItem -Path $AddonsBuildRoot -Directory | ForEach-Object {
        $shdDir = Join-Path $_.FullName "shaders"
        if (Test-Path $shdDir) {
            $dstAddonShd = Join-Path $OutputDir "engine\build\addons\$($_.Name)\shaders"
            New-Item -ItemType Directory -Force -Path $dstAddonShd | Out-Null
            Get-ChildItem -Path $shdDir -Filter "*.spv" | Copy-Item -Destination $dstAddonShd -Force
        }
    }
}

# Required runtime assets (sky, luts, pbr_pack.bin, fonts)
foreach ($sub in @("sky", "luts", "fonts")) {
    $src = Join-Path $RootDir "engine\assets\$sub"
    if (Test-Path $src) {
        $dst = Join-Path $OutputDir "engine\assets\$sub"
        New-Item -ItemType Directory -Force -Path $dst | Out-Null
        Copy-Item -Path (Join-Path $src "*") -Destination $dst -Recurse -Force
    }
}
$pbrPack = Join-Path $RootDir "engine\assets\pbr\pbr_pack.bin"
if (Test-Path $pbrPack) {
    $dstPbr = Join-Path $OutputDir "engine\assets\pbr"
    New-Item -ItemType Directory -Force -Path $dstPbr | Out-Null
    Copy-Item -Force $pbrPack (Join-Path $dstPbr "pbr_pack.bin")
}

# Copy selected project into dist/<name>/project/
$DstProj = Join-Path $OutputDir "project"
New-Item -ItemType Directory -Force -Path $DstProj | Out-Null
Copy-Item -Path (Join-Path $ProjectAbs "*") -Destination $DstProj -Recurse -Force

# 7. Optional --zip packaging via tar.exe -a -c -f
if ($MakeZip) {
    $ZipOut = Join-Path (Split-Path -Parent $OutputDir) "$SafeName-win64.zip"
    if (Test-Path $ZipOut) { Remove-Item -Force $ZipOut }
    Write-Host "[RaySeed Export] Creating ZIP archive: $ZipOut"
    $tar = Get-Command tar.exe -ErrorAction SilentlyContinue
    if ($tar) {
        & tar.exe -a -c -f $ZipOut -C (Split-Path -Parent $OutputDir) (Split-Path -Leaf $OutputDir)
    } else {
        Compress-Archive -Path $OutputDir -DestinationPath $ZipOut -Force
    }
}

Write-Host "[RaySeed Export] Done! Double-click $OutputDir\$SafeName.exe to run."
