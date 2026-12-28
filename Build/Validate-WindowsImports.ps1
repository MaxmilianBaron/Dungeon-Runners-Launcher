param([Parameter(Mandatory)][string]$Executable)
$ErrorActionPreference = 'Stop'
$contract = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'windows-xp-imports.json') -Raw | ConvertFrom-Json -AsHashtable
$manifest = Join-Path $PSScriptRoot '../core/Cargo.toml'
$cargo = if (Get-Command cargo -ErrorAction SilentlyContinue) { 'cargo' } else { Join-Path $HOME '.cargo/bin/cargo.exe' }
$file = (Get-Item -LiteralPath $Executable -ErrorAction Stop).FullName
$imports = @(& $cargo run --quiet --locked --offline --manifest-path $manifest --bin windows_imports -- $file)
if ($LASTEXITCODE -ne 0 -or !$imports.Count) { throw 'Windows XP import validation failed.' }
$modules = [Collections.Generic.HashSet[string]]::new()
foreach ($item in $imports) {
    $moduleName, $symbol = $item.Split("`t")
    if (!$contract.imports.ContainsKey($moduleName)) { throw "Unreviewed Windows dependency: $moduleName" }
    if ($contract.imports[$moduleName] -cnotcontains $symbol) { throw "Import needs XP compatibility review: $moduleName!$symbol" }
    [void]$modules.Add($moduleName)
}
Write-Output "PASS native x86 Windows 5.1 target; $($imports.Count) imports across $($modules.Count) system libraries match the XP contract."
