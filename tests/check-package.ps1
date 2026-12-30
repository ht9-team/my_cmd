$ErrorActionPreference = 'Stop'
$vswhere = Join-Path "${env:ProgramFiles(x86)}" 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$dumpbin = Get-ChildItem "$vs\VC\Tools\MSVC\*\bin\Hostx64\x64\dumpbin.exe" | Select-Object -Last 1
if (!$dumpbin) { throw 'Missing dumpbin' }
foreach ($name in 'my_cmd.exe','tools\plink.exe','tools\psftp.exe','tools\pscp.exe') {
    $exe = (Resolve-Path (Join-Path portable $name)).Path
    $report = & $dumpbin.FullName /DEPENDENTS $exe
    if ($LASTEXITCODE) { throw "Cannot inspect $exe" }
    $imports = $report | Where-Object { $_ -match '\.dll\s*$' } | ForEach-Object { $_.Trim() }
    Write-Host "$name imports $($imports -join ', ')"
    if (!$imports -or $imports -match '^(MSVCP\d+|VCRUNTIME|UCRTBASE|api-ms-win-crt-|libcrypto|libssl|libssh|toml)') {
        throw "Unexpected dynamic dependency in $name"
    }
    if ($name -ne 'my_cmd.exe') {
        $version = & $exe -V
        if ($LASTEXITCODE -or !($version -match 'Release 0\.85')) { throw "Unexpected $name version $version" }
        Write-Host $version[0]
    }
}
