# Windows 11 x64. Cache projections and precompiled WinUI headers between builds.
param([switch]$SkipWinUI)
$ErrorActionPreference = 'Stop'

function Invoke-BuildTool([string]$tool, [string[]]$arguments) {
    & $tool @arguments
    if ($LASTEXITCODE) { throw "$tool failed with exit code $LASTEXITCODE" }
}

$installer = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer"
$env:Path = "$installer;$env:Path"
if ($env:VSCMD_ARG_TGT_ARCH -ne 'x64') {
    $vs = vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (!$vs) { throw 'Install Visual Studio C++ x64 Build Tools and the Windows 11 SDK.' }
    Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
    Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64'
}

# Download pinned NuGet archives and extract just the WinRT metadata.
function Get-Metadata($name, $version, $path, $hash) {
    $dir = "obj\$name.$version"
    $file = "$dir.nupkg"
    New-Item -ItemType Directory -Force $dir | Out-Null
    $url = "https://api.nuget.org/v3-flatcontainer/$name/$version/$name.$version.nupkg"
    Invoke-BuildTool curl.exe @('-fsSL','--retry','3','-o',$file,$url)
    if ((Get-FileHash $file).Hash -ne $hash) { throw "Invalid package hash for $name" }
    Invoke-BuildTool tar.exe @('-xf',$file,'-C',$dir,$path)
    Remove-Item -LiteralPath $file
    "$dir\$path"
}

Push-Location $PSScriptRoot
try {
    New-Item -ItemType Directory -Force bin,obj | Out-Null
    $sdk = '2.7.2'
    $stamp = "$env:VCToolsVersion-$env:WindowsSDKVersion-$(Get-FileHash src\winui.hpp | Select-Object -ExpandProperty Hash)-$((Get-FileHash $PSCommandPath).Hash)"
    $flags = '/nologo','/std:c++20','/utf-8','/bigobj','/EHsc','/MT','/O1','/Gy','/W3','/D_CRT_SECURE_NO_WARNINGS','/Iobj\generated','/Fpobj\winui.pch','/Isrc'
    if (!(Test-Path obj\winui.pch) -or !(Test-Path obj\pch.obj) -or !(Test-Path obj\generated\winrt\Microsoft.UI.Xaml.h) -or
        (Get-Content obj\stamp -ErrorAction SilentlyContinue) -ne $stamp) {
        $inputs = @(
            Get-Metadata microsoft.windowsappsdk.winui $sdk metadata 59EDA5A550A80C0613D4AD8529B51241FBBBCEC20DA8A029FD9931E71F2B6435
            Get-Metadata microsoft.windowsappsdk.interactiveexperiences $sdk 'metadata/10.0.18362.0' 0C13E1AA123401481AE230B313D40304084002256013925AEE96C89F372744B5
            Get-Metadata microsoft.windowsappsdk.foundation $sdk metadata A9ADC6A1B868AA3FF4B726A27998F2C6D40DE025CA3AA5F695D7D93B04062B38
            Get-Metadata microsoft.web.webview2 '1.0.3719.77' 'lib/Microsoft.Web.WebView2.Core.winmd' 2F6BE3A10A1A8D6D1FDE986AF4131DAB344F8181FFFE75590824E0F4B037ED73
        )
        $projection = foreach ($inputPath in $inputs) { '-input'; $inputPath }
        Invoke-BuildTool cppwinrt ($projection + @('-reference','sdk','-output','obj\generated'))
        '#include "winui.hpp"' | Set-Content obj\pch.cpp -Encoding ascii
        Invoke-BuildTool cl ($flags + @('/Ycwinui.hpp','/Foobj\pch.obj','/c','obj\pch.cpp'))
        $stamp | Set-Content obj\stamp
    }
    Invoke-BuildTool rc @('/nologo','/foobj\assets.res','src\assets.rc')
    Invoke-BuildTool cl ($flags + @('/Yuwinui.hpp','/Foobj\main.obj','/Febin\ArcType.exe','src\main.cpp',
        'obj\pch.obj','obj\assets.res','/link','/SUBSYSTEM:WINDOWS','/OPT:REF','/OPT:ICF',
        'windowsapp.lib','onecoreuap.lib','user32.lib','shell32.lib','ole32.lib','xaudio2.lib'))
    Invoke-BuildTool cl @('/nologo','/std:c++20','/EHsc','/MT','/O1','/Foobj\tests.obj','/Feobj\tests.exe','/Isrc','tests\typing.cpp')
    Invoke-BuildTool .\obj\tests.exe @()
    if (!$SkipWinUI) {
        $check = Start-Process .\bin\ArcType.exe -ArgumentList '--verify' -PassThru -WindowStyle Hidden -RedirectStandardError "$pwd\obj\verify.log"
        $null = $check.Handle
        if (!$check.WaitForExit(20000)) { $check.Kill(); throw 'WinUI checks timed out.' }
        Get-Content obj\verify.log
        if ($check.ExitCode -ne 0) { throw "WinUI check failed with exit code $($check.ExitCode)" }
    }
    Get-Item bin\ArcType.exe | Select-Object FullName, Length
} finally {
    Pop-Location
}
