<#
.SYNOPSIS
  Bouwt de RgbClock-app en zet ze over wifi (adb over TCP) op je telefoon.
.EXAMPLE
  .\publish.cmd -Pair 192.168.1.50:37123 -Code 123456
  Eerste keer: koppelen. Adres en code staan op de telefoon bij
  Draadloze foutopsporing > Apparaat koppelen met koppelingscode.
.EXAMPLE
  .\publish.cmd
  Toont een venster met IP-adres en poort. Daarna bouwen, installeren en starten.
.EXAMPLE
  .\publish.cmd -NoUi
  Zonder venster: de telefoon wordt zelf gezocht.
.EXAMPLE
  .\publish.cmd -Phone 192.168.1.50:41234
  Met het adres bovenaan het scherm Draadloze foutopsporing.
#>
param(
    [string]$Phone,
    [string]$Pair,
    [string]$Code,
    [switch]$SkipBuild,
    [switch]$BuildOnly,
    [switch]$NoUi
)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$package = 'be.rgbclock.remote'
$memoryFile = Join-Path $root 'publish.local.json'

function Find-First([string[]]$Paths, [string]$Needed) {
    $Paths | Where-Object { $_ -and (Test-Path (Join-Path $_ $Needed)) } | Select-Object -First 1
}

# Gradle 8.9 does not run on every Java, for example not on 25
function Find-Java {
    $candidates = @($env:JAVA_HOME, 'D:\Android\Android Studio\jbr', "$env:ProgramFiles\Android\Android Studio\jbr")
    $candidates += Get-ChildItem "$env:ProgramFiles\Microsoft\jdk-*", "$env:ProgramFiles\Eclipse Adoptium\jdk-*", "$env:ProgramFiles\Java\jdk-*" -ErrorAction SilentlyContinue | ForEach-Object FullName
    foreach ($java in $candidates) {
        if ($java -and (Test-Path "$java\bin\java.exe") -and (Test-Path "$java\release") -and
            ((Get-Content "$java\release" -Raw) -match 'JAVA_VERSION="(\d+)') -and ([int]$Matches[1] -in 17..22)) { return $java }
    }
    throw 'Geen JDK 17 tot 22 gevonden. Installeer Android Studio, of zet JAVA_HOME.'
}

function Get-Devices {
    # Only devices over TCP that are ready, no emulators
    & $adb devices | Select-String '^(\S+)\s+device$' | ForEach-Object { $_.Matches[0].Groups[1].Value } |
        Where-Object { $_ -match ':\d+$|_adb-tls-connect' }
}

function Connect-Phone([string]$Address) {
    Write-Host "Verbinden met $Address..."
    $answer = (& $adb connect $Address) -join ' '
    if ($answer -notmatch '^(already )?connected to') { return $null }
    # A connection from before the wifi was lost stays in the list, but does not work
    $devices = @(Get-Devices)
    if ($devices -contains $Address) { return $Address }
    & $adb disconnect $Address | Out-Null
    & $adb connect $Address | Out-Null
    if (@(Get-Devices) -contains $Address) { return $Address }
    return $null
}

function Get-LastPhone {
    if (Test-Path $memoryFile) { (Get-Content $memoryFile -Raw | ConvertFrom-Json).phone }
}

# The port changes each time, the phone announces it with mDNS
function Get-AnnouncedPhones {
    & $adb mdns services | Select-String '_adb-tls-connect\S*\s+(\d+\.\d+\.\d+\.\d+:\d+)' | ForEach-Object { $_.Matches[0].Groups[1].Value } | Select-Object -Unique
}

function Find-Phone([string]$Address) {
    if ($Address) {
        if ($Address -notmatch ':\d+$') { $Address += ':5555' }
        $found = Connect-Phone $Address
        if (-not $found) { throw "Geen verbinding met $Address. Staat Draadloze foutopsporing aan, en is de poort nog dezelfde?" }
        return $found
    }
    $last = Get-LastPhone
    $ready = @(Get-Devices)
    if ($last -and $ready -contains $last) { return $last }
    if ($ready.Count -eq 1) { return $ready[0] }
    if ($ready.Count -gt 1) { throw "Meerdere telefoons verbonden: $($ready -join ', '). Kies er een met -Phone." }

    $announced = @(Get-AnnouncedPhones)
    if ($announced.Count -gt 1) { throw "Meerdere telefoons gevonden: $($announced -join ', '). Kies er een met -Phone." }
    foreach ($address in @($announced) + @($last)) {
        if ($address) {
            $found = Connect-Phone $address
            if ($found) { return $found }
        }
    }
    throw @'
Geen telefoon gevonden.
  1. Telefoon: Instellingen > Systeem > Ontwikkelaarsopties > Draadloze foutopsporing aanzetten.
  2. Eerste keer: kies daar "Apparaat koppelen met koppelingscode" en voer uit:
       .\publish.cmd -Pair <ip:poort> -Code <code>
  3. Daarna, met het adres bovenaan het scherm Draadloze foutopsporing:
       .\publish.cmd -Phone <ip:poort>
'@
}

function Publish-App([string]$Address, [bool]$Build) {
    # Before the build, so a missing phone is known at once
    if (-not $BuildOnly) { $device = Find-Phone $Address; Write-Host "Telefoon: $device" -ForegroundColor Green }

    $apk = Join-Path $root 'app\build\outputs\apk\release\app-release.apk'
    if ($Build) {
        if (-not (Test-Path "$root\local.properties")) {
            if (-not $sdk) { throw 'Geen Android SDK met platform 35 gevonden. Zet ANDROID_HOME.' }
            [IO.File]::WriteAllText("$root\local.properties", "sdk.dir=$($sdk -replace '\\', '/')`n")
        }
        $env:JAVA_HOME = Find-Java
        & "$root\gradlew.bat" -p $root :app:assembleRelease --console=plain -q
        if ($LASTEXITCODE -ne 0) { throw 'Bouwen mislukt.' }
    }
    if (-not (Test-Path $apk)) { throw "$apk bestaat niet. Bouw eerst zonder -SkipBuild." }
    Write-Host ("Gebouwd: {0} ({1:N1} MB)" -f $apk, ((Get-Item $apk).Length / 1MB)) -ForegroundColor Green
    if ($BuildOnly) { return }

    Write-Host 'Installeren...'
    & $adb -s $device install -r $apk
    if ($LASTEXITCODE -ne 0) { throw 'Installeren mislukt.' }
    @{ phone = $device } | ConvertTo-Json | Set-Content $memoryFile -Encoding utf8
    & $adb -s $device shell am start -n "$package/.MainActivity" | Out-Null
    Write-Host 'Klaar: de app staat op je telefoon.' -ForegroundColor Green
}

# Returns the address and whether to build, or nothing when the window is closed
function Show-Window([string]$Address, [bool]$Build, [string]$Message) {
    Add-Type -AssemblyName System.Windows.Forms, System.Drawing
    [Windows.Forms.Application]::EnableVisualStyles()
    $ip, $port = $Address -split ':'

    $form = New-Object Windows.Forms.Form -Property @{
        Text = 'RgbClock publiceren'; Font = New-Object Drawing.Font('Segoe UI', 10)
        ClientSize = New-Object Drawing.Size(380, 270); StartPosition = 'CenterScreen'
        FormBorderStyle = 'FixedDialog'; MaximizeBox = $false; MinimizeBox = $false; BackColor = 'White'
    }
    $add = {
        param($Type, $X, $Y, $Width, $Height, $Properties)
        $control = New-Object "Windows.Forms.$Type" -Property $Properties
        $control.SetBounds($X, $Y, $Width, $Height)
        $form.Controls.Add($control)
        $control
    }
    $null = & $add Label 20 16 340 44 @{ Text = 'Neem het adres over van het scherm Draadloze foutopsporing op je telefoon.'; ForeColor = 'DimGray' }
    $null = & $add Label 20 68 220 22 @{ Text = 'IP-adres' }
    $null = & $add Label 260 68 100 22 @{ Text = 'Poort' }
    $ipBox = & $add TextBox 20 92 225 28 @{ Name = 'ip'; AccessibleName = 'IP-adres'; Text = $ip }
    $portBox = & $add TextBox 260 92 100 28 @{ Name = 'port'; AccessibleName = 'Poort'; Text = $port; MaxLength = 5 }
    $buildBox = & $add CheckBox 20 130 340 26 @{ Text = 'Eerst opnieuw bouwen'; Checked = $Build }
    $status = & $add Label 20 160 340 56 @{ Text = $Message; ForeColor = 'Firebrick' }
    $ok = & $add Button 150 224 110 32 @{ Text = 'Publiceren'; FlatStyle = 'Flat'; BackColor = [Drawing.Color]::FromArgb(226, 64, 31); ForeColor = 'White' }
    $ok.FlatAppearance.BorderSize = 0
    $cancel = & $add Button 270 224 90 32 @{ Text = 'Annuleren'; DialogResult = 'Cancel' }
    $form.AcceptButton = $ok
    $form.CancelButton = $cancel

    # Pasting ip:port in the first box fills both
    $ipBox.Add_TextChanged({
        if ($ipBox.Text -match '^\s*([\d.]+):(\d+)\s*$') {
            $newIp, $newPort = $Matches[1], $Matches[2]
            $portBox.Text = $newPort
            $ipBox.Text = $newIp
        }
    })
    $ok.Add_Click({
        $parsed = $null
        $number = 0
        if ($ipBox.Text.Trim() -notmatch '^\d+(\.\d+){3}$' -or -not [Net.IPAddress]::TryParse($ipBox.Text.Trim(), [ref]$parsed)) {
            $status.Text = 'Dit is geen geldig IP-adres.'
            $ipBox.Focus()
        }
        elseif (-not [int]::TryParse($portBox.Text.Trim(), [ref]$number) -or $number -lt 1 -or $number -gt 65535) {
            $status.Text = 'De poort is een getal van 1 tot 65535.'
            $portBox.Focus()
        }
        else { $form.DialogResult = 'OK' }
    })
    # Usually only the port is different from last time
    $form.Add_Shown({ $form.Activate(); if ($ipBox.Text) { $portBox.Focus(); $portBox.SelectAll() } })

    $result = $form.ShowDialog()
    $form.Dispose()
    if ($result -eq 'OK') { @{ Address = "$($ipBox.Text.Trim()):$([int]$portBox.Text)"; Build = $buildBox.Checked } }
}

try {
    $adb = (Get-Command adb -ErrorAction SilentlyContinue | Select-Object -First 1).Source
    $sdk = Find-First @($env:ANDROID_HOME, $env:ANDROID_SDK_ROOT, 'D:\Android\Sdk', "$env:LOCALAPPDATA\Android\Sdk", "${env:ProgramFiles(x86)}\Android\android-sdk") 'platforms\android-35'
    if (-not $adb -and $sdk) { $adb = "$sdk\platform-tools\adb.exe" }

    if ($Pair) {
        if (-not $Code) { throw 'Geef ook de koppelingscode: -Code 123456' }
        $answer = (& $adb pair $Pair $Code) -join ' '
        Write-Host $answer
        if ($answer -notmatch 'Successfully paired') { throw 'Koppelen mislukt. De code en de poort veranderen elke keer, kijk opnieuw op de telefoon.' }
    }

    if ($Phone -or $Pair -or $BuildOnly -or $NoUi) {
        Publish-App $Phone (-not $SkipBuild)
        exit 0
    }

    # What was typed stays in the window when it fails, to correct it
    $address = @(@(Get-Devices) + @(Get-AnnouncedPhones) + @(Get-LastPhone) | Where-Object { $_ -match '^[\d.]+:\d+$' })[0]
    $build = -not $SkipBuild
    $message = ''
    while ($true) {
        $choice = Show-Window $address $build $message
        if (-not $choice) { exit 0 }
        $address = $choice.Address
        $build = $choice.Build
        try {
            Publish-App $address $build
            exit 0
        }
        catch {
            $message = $_.Exception.Message
            Write-Host $message -ForegroundColor Red
        }
    }
}
catch {
    Write-Host $_.Exception.Message -ForegroundColor Red
    exit 1
}
