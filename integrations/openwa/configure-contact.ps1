param([string]$DeviceId='')
$ErrorActionPreference='Stop'
if (-not $DeviceId) { $DeviceId=Read-Host 'Device ID kv-12hex mostrado por wifi status' }
if ($DeviceId -notmatch '^kv-[0-9a-f]{12}$') { throw 'Device ID invalido' }
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
$kvPrivate=Join-Path $PSScriptRoot 'private'
if (-not (Test-Path -LiteralPath (Join-Path $kvPrivate 'secrets.json'))) { throw 'Start private initialization first' }
$kvForm=New-Object Windows.Forms.Form
$kvForm.Text='Kid Voices - contacto de prueba autorizado'
$kvForm.ClientSize=New-Object Drawing.Size(540,260)
$kvForm.StartPosition='CenterScreen'
$kvForm.FormBorderStyle='FixedDialog'
$kvForm.MaximizeBox=$false
$kvLabel=New-Object Windows.Forms.Label
$kvLabel.Text="Introduce UN familiar de prueba (numero internacional, solo digitos).`r`nEl familiar debe tener un chat existente con la cuenta vinculada.`r`nNo se enviaran mensajes anteriores ni grabaciones infantiles."
$kvLabel.Location=New-Object Drawing.Point(20,15)
$kvLabel.Size=New-Object Drawing.Size(505,64)
$kvForm.Controls.Add($kvLabel)
$kvPhone=New-Object Windows.Forms.TextBox
$kvPhone.Location=New-Object Drawing.Point(20,85)
$kvPhone.Size=New-Object Drawing.Size(490,26)
$kvPhone.UseSystemPasswordChar=$true
$kvPhone.MaxLength=15
$kvForm.Controls.Add($kvPhone)
$kvConsent=New-Object Windows.Forms.CheckBox
$kvConsent.Text='Autorizo la prueba bidireccional con este unico contacto y audio de prueba.'
$kvConsent.Location=New-Object Drawing.Point(20,125)
$kvConsent.Size=New-Object Drawing.Size(505,42)
$kvForm.Controls.Add($kvConsent)
$kvError=New-Object Windows.Forms.Label
$kvError.Location=New-Object Drawing.Point(20,172)
$kvError.Size=New-Object Drawing.Size(500,30)
$kvForm.Controls.Add($kvError)
$kvSave=New-Object Windows.Forms.Button
$kvSave.Text='Guardar contacto autorizado'
$kvSave.Location=New-Object Drawing.Point(265,212)
$kvSave.Size=New-Object Drawing.Size(245,32)
$kvSave.Add_Click({
    $kvValue=$kvPhone.Text.Trim()
    if ($kvValue -notmatch '^[1-9][0-9]{7,14}$' -or -not $kvConsent.Checked) { $kvError.Text='Verifica numero y autorizacion de prueba.'; return }
    $kvConfig=[ordered]@{device=$DeviceId;contact=($kvValue+'@c.us');authorized_test=$true;enabled=$true;enabled_at=[DateTimeOffset]::UtcNow.ToUnixTimeSeconds()}
    $kvDestination=Join-Path $kvPrivate 'mvp.json'
    $kvTemporary=Join-Path $kvPrivate 'mvp.new'
    $kvConfig | ConvertTo-Json | Set-Content -LiteralPath $kvTemporary -Encoding UTF8
    Move-Item -LiteralPath $kvTemporary -Destination $kvDestination -Force
    $kvPhone.Clear(); $kvValue=$null; $kvForm.Close()
})
$kvForm.Controls.Add($kvSave)
$kvForm.AcceptButton=$kvSave
[void]$kvForm.ShowDialog()
$kvPhone.Clear()
