# scripts/release.ps1 -FromGitHub: the files GitHub built from the release's tag (docs/RELEASE.md, "Built by GitHub").
# Dot-sourced by release.ps1 and tests/test_release_github.py.

$GitHubRepository = 'Dekirai/DW4_PC'
$GitHubWorkflow = "$GitHubRepository/.github/workflows/release.yml"

# The model's file as the public code names it (src/game/form_file.hpp).
function Get-FormFile([string]$Root) {
    $text = [IO.File]::ReadAllText((Join-Path $Root 'src\game\form_file.hpp'))
    if ($text -notmatch 'kKuzuhamonFile\{"([a-z0-9.]+)", (\d+), "([0-9a-f]{64})"\}') { throw 'src\game\form_file.hpp names no model file' }
    return [pscustomobject]@{ Name = $Matches[1]; Bytes = [long]$Matches[2]; Sha256 = $Matches[3] }
}

# '' when the file is exactly that one, else what is wrong.
function Get-FormFileProblem([string]$Path, $Form) {
    if (-not $Path -or -not (Test-Path -LiteralPath $Path -PathType Leaf)) { return "no $($Form.Name)" }
    $size = (Get-Item -LiteralPath $Path).Length
    if ($size -ne $Form.Bytes) { return "$Path has $size bytes, src\game\form_file.hpp names $($Form.Bytes)" }
    $hash = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($hash -ne $Form.Sha256) { return "$Path has SHA-256 $hash, src\game\form_file.hpp names $($Form.Sha256): the games would refuse it" }
    return ''
}

# What `gh attestation verify` must be told so that it accepts this release only: the repository, the workflow file, the
# tag, the commit and GitHub's own machines.
function Get-ProvenanceArguments([string]$File, [string]$Release, [string]$Commit) {
    return @('attestation', 'verify', $File, '--repo', $GitHubRepository, '--signer-workflow', $GitHubWorkflow, '--source-ref', "refs/tags/v$Release",
        '--source-digest', $Commit, '--signer-digest', $Commit, '--deny-self-hosted-runners')
}

# The names of the draft's files the run takes.
function Get-GitHubFileNames([string]$Release) {
    return @("DW4_PC-$Release-windows-x64.zip", "DW4_PC-$Release-android-arm64-unsigned.apk")
}
