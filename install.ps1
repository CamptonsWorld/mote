# Installs or updates Mote for the current user. No admin rights needed.
#   irm https://raw.githubusercontent.com/CamptonsWorld/mote/main/install.ps1 | iex
& {
    $ErrorActionPreference = 'Stop'
    $ProgressPreference = 'SilentlyContinue'
    [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
    $base = 'https://github.com/CamptonsWorld/mote/releases/latest/download'
    $dir = Join-Path $env:TEMP ('mote-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory $dir | Out-Null
    try {
        $exe = Join-Path $dir 'MoteSetup.exe'
        Write-Host 'Downloading Mote...'
        Invoke-WebRequest "$base/MoteSetup.exe" -OutFile $exe -UseBasicParsing
        Invoke-WebRequest "$base/SHA256SUMS.txt" -OutFile "$dir\SHA256SUMS.txt" -UseBasicParsing
        $want = ((Get-Content "$dir\SHA256SUMS.txt" | Select-String 'MoteSetup.exe') -split '\s+')[0]
        $got = (Get-FileHash $exe -Algorithm SHA256).Hash
        if (-not $want -or $got -ne $want) { throw 'The download does not match its published checksum, so nothing was installed.' }
        $p = Start-Process $exe '--install --quiet' -Wait -PassThru
        if ($p.ExitCode) { throw "Mote's installer stopped with code $($p.ExitCode)." }
        Write-Host 'Mote is installed and running. Press Alt + E in any text box.'
    } finally { Remove-Item $dir -Recurse -Force -ErrorAction SilentlyContinue }
}
