param(
    [string]$HostLan='',
    [switch]$ConfigurarContacto,
    [switch]$ReiniciarServidor
)
$ErrorActionPreference='Stop'
$kvRoot=$PSScriptRoot
$kvOpen=Join-Path $kvRoot 'integrations\openwa'
$kvServer=Join-Path $kvRoot 'integrations\server'
$kvPrivate=Join-Path $kvOpen 'private'
$kvPython=Join-Path $kvServer '.venv\Scripts\python.exe'
$kvNode=(Get-Command node -ErrorAction Stop).Source
if (-not (Test-Path -LiteralPath $kvPython) -or -not (Test-Path -LiteralPath "$kvOpen\node_modules\@open-wa\wa-automate\dist\cli.cjs")) { throw 'Falta el entorno instalado de Kid Voices.' }
New-Item -ItemType Directory -Path $kvPrivate -Force | Out-Null
$kvUser=[Security.Principal.WindowsIdentity]::GetCurrent().Name
& icacls $kvPrivate /inheritance:r /grant:r "${kvUser}:(OI)(CI)F" 'SYSTEM:(OI)(CI)F' | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'No se pudo proteger la sesion privada.' }
& $kvNode "$kvOpen\init-private.mjs"
if ($LASTEXITCODE -ne 0) { throw 'Configuracion privada invalida.' }

function Start-KvProcess([string]$Name,[string]$Exe,[string[]]$Arguments,[string]$Directory) {
    $kvProcess=Start-Process -FilePath $Exe -ArgumentList $Arguments -WorkingDirectory $Directory -WindowStyle Hidden -PassThru -RedirectStandardOutput "$kvPrivate\$Name.stdout.log" -RedirectStandardError "$kvPrivate\$Name.stderr.log"
    $kvProcess.Id | Set-Content -LiteralPath "$kvPrivate\$Name.pid" -Encoding ASCII
    return $kvProcess
}
function Get-KvListeners([int]$Port) {
    Get-NetTCPConnection -State Listen -LocalPort $Port -ErrorAction SilentlyContinue
}
function Is-KvPrivateIP([string]$Address) {
    $kvParsed=$null
    if (-not [Net.IPAddress]::TryParse($Address,[ref]$kvParsed) -or $kvParsed.AddressFamily -ne [Net.Sockets.AddressFamily]::InterNetwork) { return $false }
    $kvBytes=$kvParsed.GetAddressBytes()
    return ($kvBytes[0] -eq 10 -or ($kvBytes[0] -eq 172 -and $kvBytes[1] -ge 16 -and $kvBytes[1] -le 31) -or ($kvBytes[0] -eq 192 -and $kvBytes[1] -eq 168))
}
function Get-KvWorkerProcesses {
    return @(Get-CimInstance Win32_Process -Filter "Name='python.exe'" | Where-Object {
        $_.CommandLine -like ('*'+$kvPython+'*') -and $_.CommandLine -match '\sopenwa_worker\.py(?:\s|$)'
    })
}

$kvListeners=@(Get-KvListeners 8080)
if ($kvListeners.Count) {
    if (@($kvListeners | Where-Object {$_.LocalAddress -ne '127.0.0.1'}).Count) { throw 'Puerto8080 no esta limitado a loopback; no se modifica el proceso.' }
    $kvHealth=Invoke-RestMethod 'http://127.0.0.1:8080/health' -TimeoutSec 5
    if ($kvHealth.version -ne '5.12.1') { throw 'Otro servidor utiliza8080; no se modifica.' }
} else {
    $null=Start-KvProcess 'openwa' $kvNode @('node_modules/@open-wa/wa-automate/dist/cli.cjs','--config','wa.config.mjs','--host','127.0.0.1','--port','8080') $kvOpen
}

if (-not $HostLan) {
    $kvIPs=@(Get-NetIPConfiguration | Where-Object {$_.IPv4DefaultGateway -and $_.NetAdapter.Status -eq 'Up'} | ForEach-Object {$_.IPv4Address.IPAddress} | Where-Object {Is-KvPrivateIP $_})
    if ($kvIPs.Count -ne 1) { throw 'Indica -HostLan con la IPv4 privada concreta del PC.' }
    $HostLan=$kvIPs[0]
}
if (-not (Is-KvPrivateIP $HostLan)) { throw 'HostLan debe ser una IPv4 privada; no se permite un bind publico.' }

$kvTLS=@(Get-KvListeners 8443)
if ($kvTLS.Count -and $ReiniciarServidor) {
    foreach ($kvConnection in $kvTLS) {
        $kvOwner=Get-CimInstance Win32_Process -Filter "ProcessId=$($kvConnection.OwningProcess)"
        if ($kvOwner.CommandLine -notlike ('*'+$kvPython+'*') -or $kvOwner.CommandLine -notmatch '\srun_voice_server\.py(?:\s|$)') { throw '8443 pertenece a otro proceso; no se detiene.' }
        Stop-Process -Id $kvConnection.OwningProcess -ErrorAction Stop
    }
    $kvTLS=@()
}
if ($kvTLS.Count) {
    if (@($kvTLS | Where-Object {$_.LocalAddress -ne $HostLan}).Count) { throw 'El servidor8443 usa otra IP. Repite con -ReiniciarServidor para reiniciar solo el servidor propio.' }
} else {
    Push-Location $kvServer
    try {
        & $kvPython 'prepare_tls.py' '--lan-ip' $HostLan '--public-ca' (Join-Path $kvRoot 'main\assets\kid_voices_test_ca.pem')
        if ($LASTEXITCODE -ne 0) { throw 'No se pudo preparar TLS.' }
    } finally { Pop-Location }
    $null=Start-KvProcess 'fastapi' $kvPython @('run_voice_server.py','--host',$HostLan,'--port','8443') $kvServer
}

if ($ConfigurarContacto -or -not (Test-Path -LiteralPath "$kvPrivate\mvp.json")) {
    Start-Process -FilePath 'powershell.exe' -ArgumentList @('-NoProfile','-ExecutionPolicy','Bypass','-File',"$kvOpen\configure-contact.ps1") -WindowStyle Normal
    Write-Output 'Guarda el unico contacto autorizado en la ventana local; repite este script si aun no lo has guardado.'
}
$kvWorkers=@(Get-KvWorkerProcesses)
if ($ReiniciarServidor) { foreach ($kvWorker in $kvWorkers) { Stop-Process -Id $kvWorker.ProcessId -ErrorAction Stop }; $kvWorkers=@() }
if ((Test-Path -LiteralPath "$kvPrivate\mvp.json") -and -not $kvWorkers.Count) {
    $null=Start-KvProcess 'bridge' $kvPython @('openwa_worker.py') $kvServer
}

$kvHealth=$null
for ($kvAttempt=0;$kvAttempt -lt 10;$kvAttempt++) {
    try { $kvHealth=Invoke-RestMethod 'http://127.0.0.1:8080/health' -TimeoutSec 2; break } catch { Start-Sleep -Milliseconds 500 }
}
if ($kvHealth -and -not $kvHealth.session.ready) {
    $kvPairActive=$false
    if (Test-Path -LiteralPath "$kvPrivate\pair.pid") {
        $kvPairId=0
        if ([int]::TryParse((Get-Content -LiteralPath "$kvPrivate\pair.pid" -Raw).Trim(),[ref]$kvPairId)) {
            $kvPairProcess=Get-CimInstance Win32_Process -Filter "ProcessId=$kvPairId"
            $kvPairActive=$null -ne $kvPairProcess -and $kvPairProcess.CommandLine -match '\spair-view\.mjs(?:\s|$)'
        }
    }
    if (-not $kvPairActive) { $null=Start-KvProcess 'pair' $kvNode @('pair-view.mjs') $kvOpen; Start-Sleep -Seconds 1 }
    Start-Process -FilePath 'C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe' -ArgumentList ('--app=file:///'+($kvPrivate.Replace('\','/')+'/pair.html'))
}
Write-Output ('FastAPI privado: https://'+$HostLan+':8443; OpenWA: http://127.0.0.1:8080')
Write-Output ('WhatsApp listo: '+[bool]$kvHealth.session.ready+'. La ESP32 debe compartir LAN. Sin flash ni cambios de particiones.')
