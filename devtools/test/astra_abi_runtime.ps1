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
& python (Join-Path $PSScriptRoot "astra_abi_layout_audit.py") --root $repoRoot
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}
& dotnet run --project (Join-Path $layoutProbe "ManagedLayoutAudit.csproj") -c Release -- $repoRoot
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}
& dotnet build (Join-Path $probe "AbiAudit.csproj") -c Debug --nologo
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
exit 0
