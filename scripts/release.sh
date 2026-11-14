#!/bin/bash
# scripts/release.sh [ARGS]: scripts/release.ps1 from Git Bash (docs/RELEASE.md), with the same PowerShell-style
# arguments, e.g.  sh scripts/release.sh -DryRun   or   sh scripts/release.sh -TestSign -Build 1 -UpdateTest
here=$(cd "$(dirname "$0")" && pwd)
exec powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$(cygpath -w "$here/release.ps1")" "$@"
