<#
.SYNOPSIS
    Publish this repository to GitHub over HTTPS without ever storing the token.

.DESCRIPTION
    1. Validates the token against the GitHub API and reads your login.
    2. Creates the repository if it does not exist yet (skipped with -SkipCreate).
    3. Renames the local branch to `main`, points `origin` at the new repository,
       and pushes.
    4. Adds descriptive topics to the repository.

    The token lives in memory only. It is used as an Authorization header for the
    REST API calls, and as an environment-scoped git `http.extraheader` for the
    push - never in a command-line argument, never in `.git/config`, never on
    disk. It is removed from the environment in `finally`.

    Because nothing is persisted, a later plain `git push` will ask for
    credentials again. Either let Git Credential Manager store a login, or re-run
    this script.

.PARAMETER RepoName
    Repository name to create/push to. Defaults to `taoyao-uefi`.

.PARAMETER Visibility
    `public` or `private`. Only used when the repository is created.

.PARAMETER SkipCreate
    Do not call the "create repository" API. Use this when the repository
    already exists, or when a fine-grained token lacks creation rights.

.PARAMETER Force
    Push with `--force`. Only use after an intentional local history rewrite.

.PARAMETER KeepAuthor
    Do not rewrite the current commit author to your GitHub noreply identity.

.EXAMPLE
    $env:GITHUB_TOKEN = 'ghp_xxxxxxxxxxxxxxxx'
    .\Scripts\publish-github.ps1

.EXAMPLE
    # token typed at a hidden prompt; repository already created on github.com
    .\Scripts\publish-github.ps1 -SkipCreate

.NOTES
    If PowerShell refuses to run the script ("running scripts is disabled"),
    use the wrapper instead:

        Scripts\publish-github.cmd
        Scripts\publish-github.cmd -SkipCreate

    Recommended token: a classic personal access token with the `repo` scope.
    A fine-grained token needs "Administration: read and write" (to create the
    repository) plus "Contents: read and write" (to push).
#>
[CmdletBinding()]
param(
    [string]$RepoName = 'taoyao-uefi',
    [ValidateSet('public', 'private')]
    [string]$Visibility = 'public',
    [string]$Description = 'EDK2/AArch64 UEFI research for Xiaomi 12 Lite (taoyao, SM7325) targeting a native Windows 11 ARM64 boot',
    [switch]$SkipCreate,
    [switch]$Force,
    [switch]$KeepAuthor
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$repoRoot = Split-Path -Parent $PSScriptRoot
if (-not (Test-Path (Join-Path $repoRoot '.git'))) {
    throw "No git repository at '$repoRoot'. Put this script in <repo>/Scripts and run it from anywhere."
}

# --------------------------------------------------------------------------- #
# helpers
# --------------------------------------------------------------------------- #

function Get-Token {
    if ($env:GITHUB_TOKEN) {
        Write-Host '      using GITHUB_TOKEN from the environment' -ForegroundColor DarkGray
        return $env:GITHUB_TOKEN.Trim()
    }

    $secure = Read-Host -AsSecureString 'GitHub token (hidden, not stored)'
    $bstr = [Runtime.InteropServices.Marshal]::SecureStringToBSTR($secure)
    try {
        return [Runtime.InteropServices.Marshal]::PtrToStringBSTR($bstr).Trim()
    }
    finally {
        [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($bstr)
    }
}

function Invoke-Git {
    # Runs git without letting stderr output turn into a terminating error
    # (PowerShell 5.1 wraps native stderr in ErrorRecord objects; git writes its
    # progress to stderr, so the default -ErrorActionPreference Stop breaks it).
    param([Parameter(ValueFromRemainingArguments = $true)][string[]]$GitArgs)

    $previous = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        $output = & git @GitArgs 2>&1
        $code = $LASTEXITCODE
    }
    finally {
        $ErrorActionPreference = $previous
    }
    [pscustomobject]@{ Output = $output; ExitCode = $code }
}

function Invoke-GitHub {
    param([string]$Method = 'GET', [string]$Uri, $Body)

    $params = @{ Method = $Method; Uri = $Uri; Headers = $script:headers; ErrorAction = 'Stop' }
    if ($null -ne $Body) {
        $params.Body = ($Body | ConvertTo-Json -Depth 4)
        $params.ContentType = 'application/json'
    }
    Invoke-RestMethod @params
}

function Get-StatusCode {
    param($ErrorRecord)
    $response = $ErrorRecord.Exception.Response
    if ($null -eq $response) { return 0 }
    try { return [int]$response.StatusCode } catch { return 0 }
}

# --------------------------------------------------------------------------- #
# 0. token
# --------------------------------------------------------------------------- #
$token = Get-Token
if ([string]::IsNullOrWhiteSpace($token)) { throw 'No token supplied.' }

$script:headers = @{
    Authorization          = "Bearer $token"
    Accept                 = 'application/vnd.github+json'
    'X-GitHub-Api-Version' = '2022-11-28'
    'User-Agent'           = 'taoyao-uefi-publish'
}

# --------------------------------------------------------------------------- #
# 1. identity
# --------------------------------------------------------------------------- #
Write-Host "`n[1/4] Verifying token ..." -ForegroundColor Cyan
try {
    $me = Invoke-GitHub -Uri 'https://api.github.com/user'
}
catch {
    $code = Get-StatusCode $_
    if ($code -eq 401) {
        throw 'GitHub rejected the token (401): invalid, expired, or missing scopes.'
    }
    throw
}
$fullName = "$($me.login)/$RepoName"
Write-Host "      authenticated as $($me.login)" -ForegroundColor Green

# --------------------------------------------------------------------------- #
# 2. repository
# --------------------------------------------------------------------------- #
if ($SkipCreate) {
    Write-Host "`n[2/4] Skipping repository creation (-SkipCreate)." -ForegroundColor Cyan
}
else {
    Write-Host "`n[2/4] Checking $fullName ..." -ForegroundColor Cyan
    $exists = $true
    try {
        Invoke-GitHub -Uri "https://api.github.com/repos/$fullName" | Out-Null
    }
    catch {
        if ((Get-StatusCode $_) -eq 404) { $exists = $false } else { throw }
    }

    if ($exists) {
        Write-Host '      already exists, reusing it' -ForegroundColor DarkGray
    }
    else {
        try {
            Invoke-GitHub -Method POST -Uri 'https://api.github.com/user/repos' -Body @{
                name         = $RepoName
                description  = $Description
                private      = ($Visibility -eq 'private')
                has_issues   = $true
                has_wiki     = $false
                has_projects = $false
            } | Out-Null
            Write-Host "      created ($Visibility)" -ForegroundColor Green
        }
        catch {
            $code = Get-StatusCode $_
            if ($code -eq 403 -or $code -eq 404) {
                throw @"
Could not create the repository (HTTP $code).
Fine-grained tokens often lack permission to create repositories. Create an
empty repository named '$RepoName' manually at https://github.com/new
(no README, no .gitignore, no license) and re-run:

    Scripts\publish-github.cmd -SkipCreate
"@
            }
            throw
        }
    }
}

# --------------------------------------------------------------------------- #
# 3. commit identity, remote, push
# --------------------------------------------------------------------------- #
Write-Host "`n[3/4] Preparing local branch ..." -ForegroundColor Cyan
Push-Location $repoRoot
try {
    $branch = Invoke-Git rev-parse --abbrev-ref HEAD
    if ($branch.ExitCode -ne 0) { throw 'git rev-parse failed; is this a valid repository?' }
    if ($branch.Output.Trim() -ne 'main') {
        $rename = Invoke-Git branch -M main
        if ($rename.ExitCode -ne 0) { throw "git branch -M failed: $($rename.Output -join ' ')" }
        Write-Host '      branch renamed to main' -ForegroundColor DarkGray
    }

    # The local placeholder identity cannot be attributed on GitHub. Nothing has
    # been pushed yet, so rewrite it - only for a clean index.
    if (-not $KeepAuthor) {
        $email = (Invoke-Git config --local user.email).Output
        $cached = Invoke-Git diff --cached --quiet
        if ($email -and "$email".Trim() -match '@taoyao\.local$' -and $cached.ExitCode -eq 0) {
            $noreply = "$($me.id)+$($me.login)@users.noreply.github.com"
            Invoke-Git config --local user.name "$($me.login)" | Out-Null
            Invoke-Git config --local user.email $noreply | Out-Null
            $amend = Invoke-Git commit --amend --reset-author --no-edit
            if ($amend.ExitCode -eq 0) {
                Write-Host "      commit author -> $($me.login) <$noreply>" -ForegroundColor DarkGray
            }
            else {
                Write-Host "      author rewrite skipped: $($amend.Output -join ' ')" -ForegroundColor Yellow
            }
        }
    }

    $remoteUrl = "https://github.com/$fullName.git"
    $remotes = (Invoke-Git remote).Output
    if ($remotes -contains 'origin') { Invoke-Git remote remove origin | Out-Null }
    $add = Invoke-Git remote add origin $remoteUrl
    if ($add.ExitCode -ne 0) { throw "git remote add failed: $($add.Output -join ' ')" }
    Write-Host "      origin -> $remoteUrl" -ForegroundColor DarkGray

    # Environment-scoped config: the credential never touches argv or disk.
    $basic = [Convert]::ToBase64String(
        [Text.Encoding]::ASCII.GetBytes("x-access-token:$token"))
    $env:GIT_CONFIG_COUNT = '1'
    $env:GIT_CONFIG_KEY_0 = "http.$remoteUrl.extraheader"
    $env:GIT_CONFIG_VALUE_0 = "Authorization: Basic $basic"
    $env:GIT_TERMINAL_PROMPT = '0'

    Write-Host "`n      pushing ..." -ForegroundColor Cyan
    $pushArgs = @('-c', 'credential.helper=', 'push', '-u', 'origin', 'main')
    if ($Force) { $pushArgs += '--force' }
    $push = Invoke-Git @pushArgs
    foreach ($line in $push.Output) { Write-Host "      $line" -ForegroundColor DarkGray }
    if ($push.ExitCode -ne 0) {
        throw @"
git push failed (exit $($push.ExitCode)).
Common causes: the remote repository has commits this branch lacks, the token
cannot write to it, or the account lacks permission. Re-run with -Force only if
you intend to replace the remote history.
"@
    }
}
finally {
    foreach ($name in 'GIT_CONFIG_COUNT', 'GIT_CONFIG_KEY_0', 'GIT_CONFIG_VALUE_0', 'GIT_TERMINAL_PROMPT') {
        Remove-Item "Env:$name" -ErrorAction SilentlyContinue
    }
    Pop-Location
}

# --------------------------------------------------------------------------- #
# 4. metadata
# --------------------------------------------------------------------------- #
Write-Host "`n[4/4] Setting repository topics ..." -ForegroundColor Cyan
$topics = @(
    'uefi', 'edk2', 'arm64', 'aarch64', 'qualcomm', 'sm7325',
    'xiaomi-12-lite', 'taoyao', 'firmware', 'reverse-engineering',
    'windows-on-arm', 'acpi'
)
try {
    Invoke-GitHub -Method PUT -Uri "https://api.github.com/repos/$fullName/topics" -Body @{ names = $topics } | Out-Null
    Write-Host "      $($topics.Count) topics set" -ForegroundColor DarkGray
}
catch {
    Write-Host "      topics skipped: $($_.Exception.Message)" -ForegroundColor Yellow
}

Write-Host @"

Published: https://github.com/$fullName

The token was not written anywhere. Later pushes will ask for credentials again
unless Git Credential Manager stores a login for github.com.

"@ -ForegroundColor Green
