# Loads the Visual Studio developer environment (MSVC, Ninja, CMake) into the current
# PowerShell session. Dot-source it in every CI step that runs CMake:
#   . .github/scripts/Enter-VsDevShell.ps1

$installerDir = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer"
$installPath = & "$installerDir\vswhere.exe" -latest -products * `
    -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $installPath) {
    throw 'No Visual Studio installation with the C++ build tools was found'
}

# The developer shell replaces VCPKG_ROOT with Visual Studio's bundled vcpkg, which
# is not the instance CI set up for the manifest's baseline.
$vcpkgRoot = $env:VCPKG_ROOT
# The developer shell's vcpkg integration calls vswhere from PATH.
$env:PATH = "$installerDir;$env:PATH"

& "$installPath\Common7\Tools\Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64 -SkipAutomaticLocation

if ($vcpkgRoot) {
    $env:VCPKG_ROOT = $vcpkgRoot
}
