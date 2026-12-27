# Runs a Wi-Fi hotspot on this laptop for hotspot.py, which starts this script and writes to it:
#   <name> and <password>, on a line each, and then: on, off, clients or quit
# The name and password are for this one hotspot only. The user's own hotspot settings are not read or changed.
# If hotspot.py goes away, there is nothing more to read, and the hotspot is turned off.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Runtime.WindowsRuntime
$null = [Windows.Networking.Connectivity.NetworkInformation, Windows.Networking.Connectivity, ContentType = WindowsRuntime]
$null = [Windows.Networking.NetworkOperators.NetworkOperatorTetheringManager, Windows.Networking.NetworkOperators, ContentType = WindowsRuntime]
$null = [Windows.Networking.NetworkOperators.NetworkOperatorTetheringSessionAccessPointConfiguration, Windows.Networking.NetworkOperators, ContentType = WindowsRuntime]

function Wait-Result($operation) {
    $type = [Windows.Networking.NetworkOperators.NetworkOperatorTetheringOperationResult]
    $method = [WindowsRuntimeSystemExtensions].GetMethods() | Where-Object {
        $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1' }
    $task = $method.MakeGenericMethod($type).Invoke($null, @($operation))
    if (-not $task.Wait(30000)) { throw 'Windows did not finish in 30 seconds' }
    if ($task.Result.Status -ne 'Success') { throw "$($task.Result.Status) $($task.Result.AdditionalErrorMessage)" }
}

function Get-Manager {
    # A VPN can be the first one, but only a real connection can be shared
    $profiles = @([Windows.Networking.Connectivity.NetworkInformation]::GetInternetConnectionProfile()) +
        @([Windows.Networking.Connectivity.NetworkInformation]::GetConnectionProfiles() | Where-Object { $_.GetNetworkConnectivityLevel() -eq 'InternetAccess' })
    $type = [Windows.Networking.NetworkOperators.NetworkOperatorTetheringManager]
    foreach ($profile in $profiles) {
        if ($null -ne $profile -and $type::GetTetheringCapabilityFromConnectionProfile($profile) -eq 'Enabled') {
            return $type::CreateFromConnectionProfile($profile)
        }
    }
    throw 'Windows cannot share this connection. A hotspot needs the laptop to have internet'
}

$started = $false
try {
    $configuration = New-Object Windows.Networking.NetworkOperators.NetworkOperatorTetheringSessionAccessPointConfiguration
    $configuration.Ssid = [Console]::In.ReadLine()
    $configuration.Passphrase = [Console]::In.ReadLine()
    $configuration.Band = 'TwoPointFourGigahertz'  # The only one the board has
    $manager = Get-Manager
    if ($manager.TetheringOperationalState -ne 'Off') { throw 'The hotspot of this laptop is in use' }
    [Console]::Out.WriteLine('ready')
    while ($null -ne ($command = [Console]::In.ReadLine()) -and $command -ne 'quit') {
        try {
            if ($command -eq 'on') {
                $started = $true
                Wait-Result $manager.StartTetheringAsync($configuration)
                [Console]::Out.WriteLine('ok')
            } elseif ($command -eq 'off') {
                Wait-Result $manager.StopTetheringAsync()
                $started = $false
                [Console]::Out.WriteLine('ok')
            } elseif ($command -eq 'clients') {
                [Console]::Out.WriteLine("ok $($manager.ClientCount)")
            } else {
                [Console]::Out.WriteLine("error unknown command")
            }
        } catch {
            [Console]::Out.WriteLine("error $($_.Exception.Message -replace '\s+', ' ')")
        }
    }
} catch {
    [Console]::Out.WriteLine("error $($_.Exception.Message -replace '\s+', ' ')")
} finally {
    if ($started) { Wait-Result $manager.StopTetheringAsync() }
}
