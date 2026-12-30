$ErrorActionPreference = 'Stop'
$exe = (Resolve-Path 'portable\my_cmd.exe').Path
$keys = @(
    'HKCU:\Software\Microsoft\Windows\CurrentVersion\App Paths\my_cmd.exe',
    'HKCU:\Software\Classes\Directory\shell\MyCmd',
    'HKCU:\Software\Classes\Directory\Background\shell\MyCmd',
    'HKCU:\Software\Classes\Drive\shell\MyCmd',
    'HKCU:\Software\Classes\SystemFileAssociations\.md\shell\MyCmdPreview'
)
function Invoke-MyCmdIntegration([string]$flag) {
    $child = Start-Process -FilePath $exe -ArgumentList $flag -PassThru -Wait
    if ($child.ExitCode) { throw "$flag failed" }
}
if ($keys | Where-Object { Test-Path $_ }) { throw 'Runner registry is not isolated' }
try {
    # An unrelated key near the end must roll back all earlier writes.
    New-Item -Path $keys[4] -Force | Out-Null
    try {
        $blocked = Start-Process -FilePath $exe -ArgumentList '--register' -PassThru -Wait
        if (!$blocked.ExitCode -or (Test-Path $keys[0]) -or (Test-Path $keys[2])) { throw 'Registration rollback' }
        if (!(Test-Path $keys[4])) { throw 'Foreign key removed' }
    } finally { Remove-Item -LiteralPath $keys[4] -Recurse -Force }
    Invoke-MyCmdIntegration '--register'
    Remove-Item -LiteralPath ($keys[2]+'\command') -Recurse -Force
    Invoke-MyCmdIntegration '--register'
    Write-Host 'Conflict rollback and partial registration repair OK'
    foreach ($key in $keys) {
        if ((Get-ItemProperty $key).MyCmdOwner -ne 'HT9.MyCmd.v1') { throw "Missing owner $key" }
    }
    if ((Get-Item $keys[0]).GetValue('') -ne $exe) { throw 'App Paths target' }
    if ((Get-Item ($keys[2]+'\command')).GetValue('') -ne ('"'+$exe+'" --here "%V"')) { throw 'Directory target' }
    if ((Get-Item ($keys[4]+'\command')).GetValue('') -ne ('"'+$exe+'" --view "%1"')) { throw 'Preview target' }
} finally {
    Invoke-MyCmdIntegration '--unregister'
}
Invoke-MyCmdIntegration '--unregister'
if ($keys | Where-Object { Test-Path $_ }) { throw 'Registry cleanup failed' }
Write-Host 'Current user registration, quoted paths and removal OK'
