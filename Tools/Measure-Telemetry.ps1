# Summarize a contiguous section of each lap, including partial laps.
[CmdletBinding()]
param(
    [Parameter(Mandatory, Position=0)]
    [string]$Path,
    [ValidateRange(0,2044)][int]$From = 0,
    [ValidateRange(0,2044)][int]$To = 2044
)
$ErrorActionPreference = 'Stop'
if ($From -gt $To) { throw 'From must not exceed To.' }
$stats = [ordered]@{}
$previous = $null
$startTimes = @{}
Import-Csv -LiteralPath $Path | ForEach-Object {
    if ([string]::IsNullOrEmpty($_.rpm) -or [string]::IsNullOrEmpty($_.lateral_m)) {
        throw 'Missing telemetry columns or incomplete CSV row.'
    }
    $lap = [int]$_.lap
    $station = [int]$_.station
    if ($lap -gt 0 -and !$startTimes.ContainsKey($lap)) {
        $startTimes[$lap] = [double]$_.time_s - [double]$_.lap_s
    }
    if ($lap -gt 0 -and $station -ge $From -and $station -le $To) {
        $key = [string]$lap
        if (!$stats.Contains($key)) {
            $stats[$key] = [pscustomobject]@{
                Lap=$lap; LapSeconds=$null; Samples=0; PeakOffsetM=0.0
                PeakStation=$station; PeakTimeS=0.0; SteeringTravelDeg=0.0
            }
        }
        $record = $stats[$key]
        $record.Samples++
        $offset = [Math]::Abs([double]$_.lateral_m)
        if ($offset -ge $record.PeakOffsetM) {
            $record.PeakOffsetM = $offset
            $record.PeakStation = $station
            $record.PeakTimeS = [Math]::Round([double]$_.time_s, 3)
        }
        if ($previous -and $previous.lap -eq $_.lap) {
            $record.SteeringTravelDeg += [Math]::Abs([double]$_.steer_deg - [double]$previous.steer_deg)
        }
        $previous = $_
    } else {
        $previous = $null
    }
}
foreach ($record in $stats.Values) {
    $next = $record.Lap + 1
    if ($startTimes.ContainsKey($next)) {
        $record.LapSeconds = [Math]::Round($startTimes[$next] - $startTimes[$record.Lap], 3)
    }
    $record.PeakOffsetM = [Math]::Round($record.PeakOffsetM, 3)
    $record.SteeringTravelDeg = [Math]::Round($record.SteeringTravelDeg, 1)
    $record
}
