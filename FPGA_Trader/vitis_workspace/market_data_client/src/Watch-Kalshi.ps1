param([string]$Port = 'COM3')
$ErrorActionPreference = 'Stop'
$uart = [System.IO.Ports.SerialPort]::new($Port,115200,[System.IO.Ports.Parity]::None,8,[System.IO.Ports.StopBits]::One)
$uart.ReadTimeout = 500
$uart.WriteTimeout = 2000
$seed = [byte[]]::new(48)
$frame = [byte[]]::new(88)
$rng = [System.Security.Cryptography.RandomNumberGenerator]::Create()
$sha = [System.Security.Cryptography.SHA256]::Create()
$sent = $false
try {
    $uart.Open()
    Write-Host "Listening on $Port at 115200. Run market_data_client in Vitis now."
    Write-Host "Press Q after startup to stop polling on the FPGA."
    while ($true) {
        if ($sent -and ![Console]::IsInputRedirected -and [Console]::KeyAvailable) {
            if ([Console]::ReadKey($true).Key -eq [ConsoleKey]::Q) {
                $uart.Write('Q')
                Write-Host 'Stop requested.'
            }
        }
        try { $line = $uart.ReadLine().Trim() }
        catch [System.TimeoutException] { continue }
        if (!$line) { continue }
        Write-Host $line
        if ($line -like '--- Kalshi*') { $sent=$false }
        if ($line -eq 'SEED READY SD02' -and !$sent) {
            $rng.GetBytes($seed)
            [System.Text.Encoding]::ASCII.GetBytes('SD02').CopyTo($frame,0)
            $seed.CopyTo($frame,4)
            $utc = [DateTimeOffset]::UtcNow
            $stamp = [BitConverter]::GetBytes([uint32]($utc.ToUnixTimeSeconds()))
            if (![BitConverter]::IsLittleEndian) { [Array]::Reverse($stamp) }
            $stamp.CopyTo($frame,52)
            $sha.ComputeHash($frame,4,52).CopyTo($frame,56)
            Write-Host ("PC UTC: " + $utc.ToString("yyyy-MM-dd HH:mm:ss"))
            for ($i=0; $i -lt $frame.Length; $i+=8) {
                $uart.Write($frame,$i,[Math]::Min(8,($frame.Length-$i)))
                Start-Sleep -Milliseconds 20
            }
            $sent = $true
            Write-Host 'Sent fresh seed and UTC. Waiting for board result.'
        } elseif ($line -like 'SEED RETRY*') {
            $sent = $false
        } elseif ($line -match '^(RNG|CHECK|ROOT) FAIL|^Error adding|^DHCP start failed') {
            throw 'Board test failed. Save the error code and restart the application.'
        } elseif ($line -eq 'POLLING STOPPED') {
            Start-Sleep -Milliseconds 500
            return
        }
    }
} finally {
    [Array]::Clear($seed,0,$seed.Length)
    [Array]::Clear($frame,0,$frame.Length)
    $sha.Dispose()
    $rng.Dispose()
    $uart.Dispose()
}
