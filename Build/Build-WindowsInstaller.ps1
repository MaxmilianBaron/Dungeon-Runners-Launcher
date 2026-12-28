param(
    [Parameter(Mandatory)][string]$OutputPath,
    [string]$WorkDirectory = (Join-Path $PSScriptRoot '../Temp/windows-native')
)
$ErrorActionPreference = 'Stop'
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$stage = [IO.Path]::GetFullPath($WorkDirectory)
$downloads = Join-Path $stage 'downloads'
[IO.Directory]::CreateDirectory($downloads) | Out-Null
$setup = $env:DR_ADDON_SETUP_WINDOWS
if (!$setup) {
    $addons = Join-Path $projectRoot '../Dungeon Runners Addons'
    if (Test-Path "$addons/Installer/main.rs") {
        $target = Join-Path $projectRoot 'Temp/host-setup'
        $cargo = if (Get-Command cargo -ErrorAction SilentlyContinue) { 'cargo' } else { Join-Path $HOME '.cargo/bin/cargo.exe' }
        & $cargo build --manifest-path "$addons/Cargo.toml" --locked --release --bin addon-setup --target-dir $target
        if ($LASTEXITCODE) { throw 'Rust setup build failed.' }
        $setup = Join-Path $target 'release/addon-setup.exe'
    }
}
function Get-Pinned([string]$Url, [string]$Name, [string]$Hash) {
    $path = Join-Path $downloads $Name
    if (-not (Test-Path -LiteralPath $path) -or (Get-FileHash -LiteralPath $path).Hash -ne $Hash) {
        Write-Output "Downloading $Name" | Out-Host
        & curl.exe --fail --location --silent --show-error --proto '=https' --proto-redir '=https' --connect-timeout 30 --max-time 180 --retry 2 --retry-delay 3 --output $path $Url
        if ($LASTEXITCODE -ne 0) { throw "Dependency download failed: $Name" }
    }
    if ((Get-FileHash -LiteralPath $path).Hash -ne $Hash) { throw "Dependency verification failed: $Name" }
    return $path
}
$mbed = Get-Pinned 'https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2' 'mbedtls-3.6.8.tar.bz2' 'bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b'
$miniz = Get-Pinned 'https://github.com/richgel999/miniz/releases/download/3.1.2/miniz-3.1.2.zip' 'miniz.zip' 'f0446d863f9c19926ad9483c523fdc42e42b8d4a6a431d27e09d49c79a140d9a'
$roots = Join-Path $projectRoot 'src/Client.Windows/cacert.pem'
if ((Get-FileHash -LiteralPath $roots).Hash -ne 'a41b5d356aea97a529fe27e0f7316d2f9d946d75927476cf9cf1b90637d00505') { throw 'Bundled certificate verification failed.' }
if (-not (Test-Path -LiteralPath (Join-Path $stage 'mbedtls-3.6.8'))) {
    Write-Output 'Extracting Mbed TLS.'
    & python -m tarfile -e $mbed $stage
    if ($LASTEXITCODE -ne 0) { throw 'TLS dependency extraction failed.' }
}
if (-not (Test-Path -LiteralPath (Join-Path $stage 'miniz'))) {
    Write-Output 'Extracting miniz.'
    [IO.Compression.ZipFile]::ExtractToDirectory($miniz, (Join-Path $stage 'miniz'))
}
Write-Output 'Configuring the native toolchain.'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$installation = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.v141.x86.x64 -property installationPath
if (-not $installation) { throw 'Install the Visual Studio v141 x86/x64 and Windows XP support components.' }
$compilerRoot = Join-Path $installation 'VC/Tools/MSVC/14.16.27023'
if (-not (Test-Path -LiteralPath (Join-Path $compilerRoot 'bin/Hostx64/x86/cl.exe'))) { throw 'Install the Visual Studio v141 x86/x64 and Windows XP support components.' }
$sdkRoot = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10'
$sdk = @(Get-ChildItem -LiteralPath (Join-Path $sdkRoot 'Lib') -Directory | Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'um/x86/kernel32.lib') } | Sort-Object Name -Descending)[0].Name
$crt = '10.0.10240.0'
if (-not (Test-Path -LiteralPath (Join-Path $sdkRoot "Lib/$crt/ucrt/x86/libucrt.lib"))) { throw 'The Windows 10 10240 static CRT is required for XP targeting.' }
$env:PATH = (Join-Path $compilerRoot 'bin/Hostx64/x86') + ';' + (Join-Path $compilerRoot 'bin/Hostx64/x64') + ';' + (Join-Path $sdkRoot "bin/$sdk/x64") + ';' + $env:PATH
$env:INCLUDE = @((Join-Path $compilerRoot 'include'), (Join-Path $sdkRoot "Include/$crt/ucrt"), (Join-Path $sdkRoot "Include/$sdk/shared"), (Join-Path $sdkRoot "Include/$sdk/um")) -join ';'
$env:LIB = @((Join-Path $compilerRoot 'lib/x86'), (Join-Path $sdkRoot "Lib/$crt/ucrt/x86"), (Join-Path $sdkRoot "Lib/$sdk/um/x86")) -join ';'
$env:VSLANG = '1033'
$resourceCompiler = (Join-Path $sdkRoot "bin/$sdk/x64/rc.exe").Replace('\','/')
$notices = Join-Path $stage 'notices.txt'
$noticeText = @(
    'AardvarkLauncher and AardvarkManifest (MIT)'
    (Get-Content -Raw -LiteralPath (Join-Path $projectRoot 'LICENSE'))
    (Get-Content -Raw -LiteralPath (Join-Path $projectRoot 'NOTICE.txt'))
    'Mbed TLS 3.6.8 (Apache-2.0)'
    (Get-Content -Raw -LiteralPath (Join-Path $stage 'mbedtls-3.6.8/LICENSE'))
    'miniz 3.1.2 (MIT)'
    (Get-Content -Raw -LiteralPath (Join-Path $stage 'miniz/LICENSE'))
    'Mozilla CA certificate bundle (MPL-2.0)'
    (Get-Content -Raw -LiteralPath (Join-Path $projectRoot 'licenses/windows/MPL-2.0.txt'))
    (Get-Content -Raw -LiteralPath (Join-Path $projectRoot 'src/Client.Launcher/Assets/Fonts/LICENSE.txt'))
)
[IO.File]::WriteAllLines($notices, $noticeText)
$source = Join-Path $projectRoot 'src/Client.Windows'

$identity = Join-Path $stage 'identity.txt'
[IO.File]::WriteAllText($identity, 'Dungeon-Runners-Windows-Bundle:1')
function Resource-Line([int]$Id, [string]$Type, [string]$Path) { return "$Id $Type " + '"' + ([IO.Path]::GetFullPath($Path).Replace('\','/')) + '"' }
$resources = @(
    '#include <windows.h>'
    (Resource-Line 1 'ICON' (Join-Path $projectRoot 'src/Client.Launcher/Assets/DungeonRunners.ico'))
    (Resource-Line 1 '24' (Join-Path $source 'app.manifest'))
    (Resource-Line 101 'RCDATA' $roots)
    (Resource-Line 102 'RCDATA' (Join-Path $projectRoot 'src/Client.Core/client-compatibility.json'))
    (Resource-Line 103 'RCDATA' $notices)
    (Resource-Line 105 'RCDATA' $identity)
    (Resource-Line 106 'RCDATA' (Join-Path $projectRoot 'src/Client.Core/addon-catalog.json'))
    (Resource-Line 107 'RCDATA' (Join-Path $projectRoot 'src/Client.Core/directx-components.json'))
    (Resource-Line 201 'RCDATA' (Join-Path $projectRoot 'src/Client.Launcher/Assets/AdBackground.png'))
    (Resource-Line 203 'RCDATA' (Join-Path $projectRoot 'src/Client.Launcher/Assets/AdFrame_DRLogo.png'))
    (Resource-Line 204 'RCDATA' (Join-Path $source 'Fonts/SourceSerif4-Regular.ttf'))
)
if ($setup) {
    $resources += (Resource-Line 150 'RCDATA' (Resolve-Path -LiteralPath $setup).Path)
}
$resources += @(1..24 | ForEach-Object {
    Resource-Line (300 + $_) 'RCDATA' (Join-Path $projectRoot ('src/Client.Launcher/Assets/Load_{0:D2}.png' -f $_))
})
$resourceFile = Join-Path $stage 'installer.rc'
[IO.File]::WriteAllLines($resourceFile, $resources)
$build = Join-Path $stage 'build'
$compilerRoot = $compilerRoot.Replace('\','/')
$stage = $stage.Replace('\','/')
$resourceFile = $resourceFile.Replace('\','/')
$compiler = "$compilerRoot/bin/Hostx64/x86/cl.exe"
$configureArguments = @(
    '--fresh', '-S', $source, '-B', $build, '-G', 'Ninja'
    '-DCMAKE_BUILD_TYPE=Release'
    '-DCMAKE_POLICY_VERSION_MINIMUM=3.5'
    "-DCMAKE_C_COMPILER=$compiler"
    "-DCMAKE_CXX_COMPILER=$compiler"
    "-DCMAKE_RC_COMPILER=$resourceCompiler"
    "-DDEPENDENCIES=$stage"
    "-DRESOURCES=$resourceFile"
)
& cmake @configureArguments
if ($LASTEXITCODE -ne 0) { throw 'Windows installer configuration failed.' }
& cmake --build $build --parallel 4
if ($LASTEXITCODE -ne 0) { throw 'Windows installer build failed.' }
$destination = [IO.Path]::GetFullPath($OutputPath)
[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($destination)) | Out-Null
Copy-Item -LiteralPath (Join-Path $build 'DungeonRunnersWindows.exe') -Destination $destination -Force
& (Join-Path $PSScriptRoot 'Validate-WindowsImports.ps1') -Executable $destination
Write-Output $destination
