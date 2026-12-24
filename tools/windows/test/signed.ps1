# The signatures of a test-signed Windows build (sign_test in the release workflow): the setup's before it is run, then
# those of the installed Origin.exe and Uninstall.exe and of the portable zip's Origin.exe. Each must be intact, made by
# the certificate named here, and on a file of this version.
# For a throwaway PC only: it trusts the test certificate, and installs Origin.
#   signed.ps1 -Dist <folder> -Version X.Y.Z -Thumbprint <the certificate's SHA-1> -Uninstaller <SHA-256 of the signed one>
param(
  [Parameter(Mandatory)][string]$Dist,
  [Parameter(Mandatory)][string]$Version,
  [Parameter(Mandatory)][string]$Thumbprint,
  [Parameter(Mandatory)][string]$Uninstaller
)
$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true') { throw 'this trusts a test certificate and installs Origin: only on a GitHub runner' }

function Test-Signed([string]$File) {
  $s = Get-AuthenticodeSignature -LiteralPath $File
  $v = (Get-Item -LiteralPath $File).VersionInfo
  "$File`n  $($s.Status), $($s.SignerCertificate.Subject), timestamp: $($s.TimeStamperCertificate.Subject), $($v.ProductName) $($v.ProductVersion)"
  if ($s.Status -ne 'Valid') { throw "${File}: $($s.StatusMessage)" }
  if ($s.SignerCertificate.Thumbprint -ne $Thumbprint) { throw "${File}: signed by another certificate" }
  if ($v.ProductName -ne 'Origin' -or $v.ProductVersion -ne $Version) { throw "${File}: not Origin $Version" }
}

$setup = Join-Path $Dist "io.github.betterstremio.origin_${Version}_windows_setup.exe"
# The test certificate is its own root: trusted here, so that Valid means an intact file and nothing else is let through.
$cert = (Get-AuthenticodeSignature -LiteralPath $setup).SignerCertificate
if (-not $cert -or $cert.Thumbprint -ne $Thumbprint) { throw "${setup}: not signed by $Thumbprint" }
$root = [System.Security.Cryptography.X509Certificates.X509Store]::new('Root', 'LocalMachine')
$root.Open('ReadWrite'); $root.Add($cert); $root.Close()
Test-Signed $setup

$work = Join-Path $env:RUNNER_TEMP "signed-$([guid]::NewGuid())"
$installed = Join-Path $work 'installed'
New-Item -ItemType Directory $installed | Out-Null
$p = Start-Process -FilePath $setup -ArgumentList '/S', "/D=$installed" -Wait -PassThru
if ($p.ExitCode -ne 0) { throw "the setup ended with $($p.ExitCode)" }
Test-Signed "$installed\Origin.exe"
Test-Signed "$installed\Uninstall.exe"
if ((Get-FileHash "$installed\Uninstall.exe").Hash -ne $Uninstaller) { throw 'the installed uninstaller is not the one that was signed' }

Expand-Archive -LiteralPath (Join-Path $Dist "io.github.betterstremio.origin_${Version}_windows_portable.zip") -DestinationPath "$work\portable"
Test-Signed "$work\portable\Origin\Origin.exe"
if ((Get-FileHash "$work\portable\Origin\Origin.exe").Hash -ne (Get-FileHash "$installed\Origin.exe").Hash) { throw 'the setup and the portable zip hold different Origin.exe files' }
'every signature is right'
