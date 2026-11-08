# SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Tiny client for the VR camera harness on tcp/127.0.0.1:9930.
# Usage:
#   . .\vr-harness.ps1
#   vr status
#   vr scan 0x10000000 0x20000000
#   vr "filter changed"
#   vr list 40

function vr {
    param(
        [Parameter(ValueFromRemainingArguments = $true)]
        [string[]] $Command
    )
    $line = ($Command -join ' ').Trim()
    if (-not $line) {
        $line = 'help'
    }

    $client = New-Object Net.Sockets.TcpClient
    try {
        $client.Connect('127.0.0.1', 9930)
    } catch {
        Write-Host "harness not up on 9930: $($_.Exception.Message)"
        return
    }

    $stream = $client.GetStream()
    $writer = New-Object IO.StreamWriter $stream
    $reader = New-Object IO.StreamReader $stream
    $writer.AutoFlush = $true

    $writer.WriteLine($line)
    $writer.WriteLine('quit')

    while (-not $reader.EndOfStream) {
        $reply = $reader.ReadLine()
        if ($reply -eq $null) { break }
        if ($reply -ne 'OK bye') { Write-Host $reply }
    }

    $reader.Dispose()
    $writer.Dispose()
    $stream.Dispose()
    $client.Close()
}
