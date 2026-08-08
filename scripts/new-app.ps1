# Create a new application from this emgui_webgpu template.
#
# Usage (from the template repo root, or via scripts\new-app.cmd):
#   .\scripts\new-app.ps1 MyApp
#   .\scripts\new-app.ps1 MyApp -OutDir C:\src\MyApp
#
# Copies the template (excluding build trees / .git), renames the CMake project,
# rewrites common "emgui_webgpu" identifiers to the new name, and retargets
# README.md for a concrete app (drops the scaffold section, renames binaries).

[CmdletBinding()]
param(
    [Parameter(Mandatory = $true, Position = 0)]
    [string]$Name,

    [string]$OutDir = ""
)

$ErrorActionPreference = "Stop"

if ($Name -notmatch '^[A-Za-z_][A-Za-z0-9_]*$') {
    throw "Name '$Name' is invalid. Use a CMake-safe identifier: letters, digits, underscore; must not start with a digit."
}

$TemplateRoot = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
if (-not (Test-Path (Join-Path $TemplateRoot "CMakeLists.txt"))) {
    throw "Could not find template root (expected CMakeLists.txt next to scripts/)."
}

if ([string]::IsNullOrWhiteSpace($OutDir)) {
    $OutDir = Join-Path (Split-Path -Parent $TemplateRoot) $Name
} else {
    $OutDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir)
}

if (Test-Path $OutDir) {
    throw "Destination already exists: $OutDir"
}

$excludeDirNames = @(
    '.git', '.vs', '.vscode', 'build', 'build-em', 'out', 'cmake-build-debug', 'cmake-build-release', '_ref'
)

function Should-SkipPath([string]$FullPath, [string]$Root, [string]$DestRoot) {
    # Never copy into / through the destination when it lives under the template tree.
    if ($DestRoot -and ($FullPath -eq $DestRoot -or $FullPath.StartsWith($DestRoot + [IO.Path]::DirectorySeparatorChar) -or $FullPath.StartsWith($DestRoot + [IO.Path]::AltDirectorySeparatorChar))) {
        return $true
    }
    $rel = $FullPath.Substring($Root.Length).TrimStart('\', '/')
    if ([string]::IsNullOrEmpty($rel)) { return $false }
    $parts = $rel -split '[\\/]'
    foreach ($p in $parts) {
        if ($excludeDirNames -contains $p) { return $true }
        if ($p -like 'build-*') { return $true }
        if ($p -like 'cmake-build-*') { return $true }
        if ($p -like '_tmp*') { return $true }
    }
    return $false
}

Write-Host "Scaffolding '$Name' from template:"
Write-Host "  source: $TemplateRoot"
Write-Host "  dest:   $OutDir"

New-Item -ItemType Directory -Path $OutDir | Out-Null

Get-ChildItem -Path $TemplateRoot -Recurse -Force | ForEach-Object {
    if (Should-SkipPath $_.FullName $TemplateRoot $OutDir) { return }
    $rel = $_.FullName.Substring($TemplateRoot.Length).TrimStart('\', '/')
    $dest = Join-Path $OutDir $rel
    if ($_.PSIsContainer) {
        if (-not (Test-Path $dest)) {
            New-Item -ItemType Directory -Path $dest | Out-Null
        }
    } else {
        $parent = Split-Path -Parent $dest
        if (-not (Test-Path $parent)) {
            New-Item -ItemType Directory -Path $parent | Out-Null
        }
        Copy-Item -LiteralPath $_.FullName -Destination $dest -Force
    }
}

# Text replacements in common project files (order matters: longer tokens first).
$textFiles = @(
    'CMakeLists.txt',
    'README.md',
    'agents.md',
    'web\shell.html',
    'src\main.cpp',
    'tests\smoke_test.cpp',
    'third_party\README.md',
    'agents\drafts\issues\_template.md',
    'agents\drafts\prs\_template.md',
    'docs\code_style.md',
    'docs\doc_style.md'
)

$replacements = @(
    @{ From = 'emgui_webgpu_tests'; To = "${Name}_tests" },
    @{ From = 'EmguiWebgpuSmoke'; To = "${Name}Smoke" },
    @{ From = 'project(emgui_webgpu)'; To = "project($Name)" },
    @{ From = '# emgui_webgpu'; To = "# $Name" },
    @{ From = '<title>emgui_webgpu</title>'; To = "<title>$Name</title>" },
    @{ From = '"emgui_webgpu"'; To = "`"$Name`"" },
    @{ From = 'emgui_webgpu.html'; To = "$Name.html" },
    @{ From = 'emgui_webgpu.exe'; To = "$Name.exe" },
    @{ From = 'Begin("emgui_webgpu")'; To = "Begin(`"$Name`")" }
)

$utf8NoBom = New-Object System.Text.UTF8Encoding $false

function Read-Utf8Text([string]$Path) {
    $bytes = [System.IO.File]::ReadAllBytes($Path)
    if ($bytes.Length -ge 3 -and $bytes[0] -eq 0xEF -and $bytes[1] -eq 0xBB -and $bytes[2] -eq 0xBF) {
        return $utf8NoBom.GetString($bytes, 3, $bytes.Length - 3)
    }
    return $utf8NoBom.GetString($bytes)
}

function Write-Utf8Text([string]$Path, [string]$Content) {
    # Normalize to LF so scaffolded trees match .gitattributes (*.md / sources eol=lf).
    $normalized = $Content.Replace("`r`n", "`n").Replace("`r", "`n")
    [System.IO.File]::WriteAllText($Path, $normalized, $utf8NoBom)
}

function Tailor-AppReadme([string]$Content, [string]$AppName) {
    # Concrete app README: not the upstream template guide.
    $out = $Content.Replace('Minimal template app:', "Minimal $AppName app:")

    # Drop the whole "Create a new app from this template" section (until next ##).
    $out = [regex]::Replace(
        $out,
        '(?ms)^## Create a new app from this template\r?\n.*?(?=^## )',
        ''
    )

    # Layout: derived apps keep helper scripts but are not a scaffold source.
    $out = $out.Replace(
        'scripts/          new-app.* (scaffold); format-src.* (clang-format); check-nonascii-src.*',
        'scripts/          format-src.* (clang-format); check-nonascii-src.* (ASCII check; see docs/code_style.md)'
    )

    return $out
}

foreach ($rel in $textFiles) {
    $path = Join-Path $OutDir $rel
    if (-not (Test-Path $path)) { continue }
    $content = Read-Utf8Text $path
    foreach ($r in $replacements) {
        $content = $content.Replace($r.From, $r.To)
    }
    # README / docs: remaining standalone "emgui_webgpu" word -> Name (avoid third_party paths).
    if ($rel -eq 'README.md' -or $rel -eq 'CMakeLists.txt' -or $rel -eq 'src\main.cpp') {
        $content = [regex]::Replace($content, '\bemgui_webgpu\b', $Name)
    }
    if ($rel -eq 'README.md') {
        $content = Tailor-AppReadme $content $Name
    }
    Write-Utf8Text $path $content
}

Write-Host ""
Write-Host "Created $OutDir"
Write-Host "Next:"
Write-Host "  cd $OutDir"
Write-Host "  cmake -S . -B build -G `"Visual Studio 18 2026`" -A x64"
Write-Host "  cmake --build build --config Release"
Write-Host "  ctest --test-dir build -C Release"
