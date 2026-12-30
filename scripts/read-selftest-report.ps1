function Read-SelftestReport ([string] $Path) {
    if (-not $Path -or -not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        throw "Self-test report is missing: $Path"
    }

    $lines = @(Get-Content -LiteralPath $Path)
    if (-not $lines -or $lines[-1] -cnotmatch '^SELFTEST SUMMARY: (?<total>[0-9]+) checks, (?<passed>[0-9]+) passed, (?<failed>[0-9]+) failed$') {
        throw "Self-test report has no completion summary: $Path"
    }

    $total = [int] $Matches.total
    $passed = [int] $Matches.passed
    $failed = [int] $Matches.failed
    $passLines = ($lines | Select-String -CaseSensitive -Pattern '^PASS  ').Count
    $failLines = ($lines | Select-String -CaseSensitive -Pattern '^FAIL  ').Count
    if ($total -le 0 -or $total -ne ($passed + $failed) -or $passLines -ne $passed -or $failLines -ne $failed) {
        throw "Self-test report counts do not match its check results: $Path"
    }

    [PSCustomObject] @{ Total = $total; Passed = $passed; Failed = $failed }
}
