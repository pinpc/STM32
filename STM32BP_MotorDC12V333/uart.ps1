# uart.ps1 - interaktives Serial-Terminal fuer COM30 @ 115200 8N1
# Lauscht auf die Board-Ausgabe UND erlaubt das Senden von Befehlen.
# Beenden: Strg+C oder Kommando "exit".
param(
    [string]$PortName = "COM30",
    [int]$Baud = 115200
)

$ErrorActionPreference = "Stop"

try {
    $port = New-Object System.IO.Ports.SerialPort $PortName, $Baud, [System.IO.Ports.Parity]::None, 8, [System.IO.Ports.StopBits]::One
    $port.Handshake = [System.IO.Ports.Handshake]::None
    $port.NewLine = "`r`n"
    $port.ReadTimeout = 500
    $port.Open()
} catch {
    Write-Host "FEHLER: Konnte $PortName nicht oeffnen: $($_.Exception.Message)" -ForegroundColor Red
    Write-Host "Ist der COM-Port evtl. noch von einem anderen Programm (VS Code / PuTTY) belegt?" -ForegroundColor Yellow
    exit 1
}

Write-Host "=== $PortName @ $Baud 8N1 geoeffnet ===" -ForegroundColor Green
Write-Host "Tippe Befehle (z.B. PL10 / PR30 / 100) und ENTER zum Senden." -ForegroundColor Green
Write-Host "Beenden: 'exit' + ENTER oder Strg+C." -ForegroundColor Green
Write-Host "-------------------------------------------" -ForegroundColor DarkGray

# Hintergrund: RX laufend anzeigen
$script:running = $true
$reader = [System.Threading.Thread]::new({
    param($p)
    $buf = New-Object char[] 256
    while ($script:running) {
        try {
            $n = $p.Read($buf, 0, $buf.Length)
            if ($n -gt 0) {
                [Console]::Out.Write((New-Object string($buf, 0, $n)))
            }
        } catch [System.TimeoutException] {
        } catch {
            break
        }
    }
})
$reader.IsBackground = $true
$reader.Start($port)

# Hauptschleife: Senden
while ($script:running) {
    $line = [Console]::In.ReadLine()
    if ($null -eq $line) { break }
    if ($line -eq "exit") { break }
    try {
        $port.Write($line + "`r`n")
    } catch {
        Write-Host "Senden fehlgeschlagen: $($_.Exception.Message)" -ForegroundColor Red
    }
}

$script:running = $false
Start-Sleep -Milliseconds 200
if ($port.IsOpen) { $port.Close() }
$port.Dispose()
Write-Host "`n=== $PortName geschlossen ===" -ForegroundColor Green
