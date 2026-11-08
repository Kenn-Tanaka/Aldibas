param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [string]$Photo = 'analysis/natural-save/output/reference.png',
    [string]$Output = 'analysis/natural-save/monochrome-preview-performance.json'
)
$ErrorActionPreference = 'Stop'
$photoPath = (Resolve-Path -LiteralPath $Photo).Path
$before = (Get-FileHash -Algorithm SHA256 -LiteralPath $photoPath).Hash
$results = @()
foreach ($format in 0..1) {
    foreach ($method in 0..2) {
        foreach ($cancel in 0..1) {
            $line = & $Executable 7680 4016 8 $format $cancel $method '-' $photoPath
            if ($LASTEXITCODE -ne 0) { throw "Preview failed: format=$format method=$method cancel=$cancel" }
            $line
            $results += ($line -replace '^METRIC ', '') | ConvertFrom-Json
        }
    }
}
if ($before -ne (Get-FileHash -Algorithm SHA256 -LiteralPath $photoPath).Hash) { throw 'Input file changed' }
@{ input = $Photo; input_sha256 = $before; results = $results } | ConvertTo-Json -Depth 5 | Set-Content -Encoding utf8 -LiteralPath $Output
