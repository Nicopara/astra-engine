param(
    [string]$Editor = "",
    [switch]$RequirePhysX,
    [string]$Report = ""
)
$ErrorActionPreference = "Continue"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "../..")).Path
$probe = Join-Path $PSScriptRoot "astra_abi_runtime_probe"
$expected = Join-Path $probe "expected_exports.txt"
if ([string]::IsNullOrEmpty($Editor)) {
    $Editor = Join-Path $repoRoot "bin/godot.windows.editor.x86_64.mono.console.exe"
}
$mainExecutable = $Editor -replace '\.console\.exe$', '.exe'

& python (Join-Path $PSScriptRoot "astra_abi_export_audit.py") --root $repoRoot --executable $mainExecutable --write-expected $expected
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}
$layoutProbe = Join-Path $PSScriptRoot "astra_abi_managed_layout_probe"
$assemblySolution = Join-Path $PSScriptRoot "AstraAbiAssemblies.sln"
$nugetSources = @(
    "--source", (Join-Path $repoRoot "bin/GodotSharp/Tools/nupkgs"),
    "--source", "https://api.nuget.org/v3/index.json"
)
& dotnet build $assemblySolution -c Release --nologo @nugetSources
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}
& python (Join-Path $PSScriptRoot "astra_abi_layout_audit.py") --root $repoRoot
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}
& dotnet build (Join-Path $layoutProbe "ManagedLayoutAudit.csproj") -c Release --nologo @nugetSources
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}
& dotnet (Join-Path $layoutProbe "bin/Release/net10.0/ManagedLayoutAudit.dll") $repoRoot
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}
& dotnet build (Join-Path $probe "AbiAudit.csproj") -c Debug --nologo @nugetSources
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

if ($RequirePhysx) {
    $env:ASTRA_ABI_REQUIRE_PHYSX = "1"
} else {
    Remove-Item Env:ASTRA_ABI_REQUIRE_PHYSX -ErrorAction SilentlyContinue
}
if (-not [string]::IsNullOrEmpty($Report)) {
    $env:ASTRA_ABI_REPORT = $Report
} else {
    Remove-Item Env:ASTRA_ABI_REPORT -ErrorAction SilentlyContinue
}
$lines = & $Editor --headless --max-fps 60 --path $probe --quit-after 900 2>&1 | ForEach-Object { "$_" }
$code = $LASTEXITCODE
$lines | Write-Output
if ($code -ne 0) {
    exit $code
}
if (@($lines | Where-Object { $_ -match "^ABI_RUNTIME_AUDIT\|TOTAL\|" }).Count -eq 0) {
    Write-Error "Runtime ABI audit did not produce its TOTAL marker; the C# probe did not run."
    exit 1
}
$lifetimeProbe = Join-Path $PSScriptRoot "astra_abi_lifetime_probe"
& dotnet build (Join-Path $lifetimeProbe "AstraAbiLifetimeProbe.csproj") -c Debug --nologo @nugetSources
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}
$lifetimeLines = & $Editor --headless --max-fps 60 --path $lifetimeProbe --quit-after 1800 2>&1 | ForEach-Object { "$_" }
$code = $LASTEXITCODE
$lifetimeLines | Write-Output
if ($code -ne 0) {
    exit $code
}
if (@($lifetimeLines | Where-Object { $_ -match "^ABI_LIFETIME_AUDIT\|TOTAL\|owners=5\|failures=0$" }).Count -eq 0) {
    Write-Error "Native-owner lifetime audit did not complete cleanly."
    exit 1
}
exit 0
