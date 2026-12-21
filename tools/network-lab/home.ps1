param(
    [Parameter(Mandatory)] [string] $ApiUrl,
    [Parameter(Mandatory)] [string] $Owner,
    [ValidateSet('host','join')] [string] $Role = 'join',
    [ValidateSet('auto','ice','tcp','relay')] [string] $Route = 'auto',
    [string] $DirectAddress,
    [string] $RelayCa
)
$ErrorActionPreference = 'Stop'
if ($env:LAB_TOKEN -notmatch '^[a-f0-9]{64}$') { throw 'Set LAB_TOKEN in this shell to a test account session token.' }
$labEnvironment = @{
    LAB_API_URL = $ApiUrl
    LAB_OWNER = $Owner
    LAB_DIRECT_ADDRESS = $DirectAddress
    LAB_RELAY_CA = $RelayCa
    LCE_NETWORK_DEVELOPER_BUILD = '1'
    LIVE_P2P_DEBUG = '1'
    LIVE_FORCE_ROUTE = $Route
}
if ($RelayCa) { $labEnvironment.NODE_EXTRA_CA_CERTS = (Resolve-Path -LiteralPath $RelayCa).Path }
$previous = @{}
try {
    foreach ($item in $labEnvironment.GetEnumerator()) {
        $previous[$item.Key] = [Environment]::GetEnvironmentVariable($item.Key)
        [Environment]::SetEnvironmentVariable($item.Key, $item.Value)
    }
    & node (Join-Path $PSScriptRoot 'peer.mjs') $Role
    if ($LASTEXITCODE -ne 0) { throw "The network test exited with code $LASTEXITCODE." }
} finally {
    foreach ($item in $previous.GetEnumerator()) {
        [Environment]::SetEnvironmentVariable($item.Key, $item.Value)
    }
}
