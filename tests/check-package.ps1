$ErrorActionPreference = 'Stop'
$vswhere = Join-Path "${env:ProgramFiles(x86)}" 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$dumpbin = Get-ChildItem "$vs\VC\Tools\MSVC\*\bin\Hostx64\x64\dumpbin.exe" | Select-Object -Last 1
if (!$dumpbin) { throw 'Missing dumpbin' }
$files = @(Get-ChildItem -Force portable)
if ($files.Count -ne 1 -or $files[0].Name -ne 'my_cmd.exe') {
    throw 'The portable archive must contain only my_cmd.exe'
}
$exe = $files[0].FullName
$report = & $dumpbin.FullName /DEPENDENTS $exe
if ($LASTEXITCODE) { throw "Cannot inspect $exe" }
$imports = $report | Where-Object { $_ -match '\.dll\s*$' } | ForEach-Object { $_.Trim() }
Write-Host "my_cmd.exe imports $($imports -join ', ')"
$allowed = 'ADVAPI32.dll','COMDLG32.dll','D2D1.dll','DWRITE.dll','DWMAPI.dll','GDI32.dll',
           'IMM32.dll','KERNEL32.dll','KtmW32.dll','OLE32.dll','WindowsCodecs.dll','SHELL32.dll','USER32.dll','WS2_32.dll'
if (!$imports -or ($imports | Where-Object { $_ -notin $allowed })) {
    throw 'Unexpected dynamic dependency in my_cmd.exe'
}
Write-Host "Single executable $($files[0].Length) bytes"
Get-FileHash -Algorithm SHA256 $exe | Format-List
