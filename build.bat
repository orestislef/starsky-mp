@echo off
rem builds the 32-bit mod (build\mod\starsky_mp.asi + shmp_host.exe) and the relay server.
setlocal

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (
    echo visual studio with the c++ tools was not found
    exit /b 1
)
call "%VSDIR%\VC\Auxiliary\Build\vcvarsall.bat" x86 >nul || exit /b 1

if not exist "%~dp0join.key" (
    echo creating join.key
    powershell -NoProfile -Command "$b = New-Object byte[] 16; [Security.Cryptography.RandomNumberGenerator]::Create().GetBytes($b); Set-Content -Path '%~dp0join.key' -Encoding ascii -Value (-join ($b | ForEach-Object { $_.ToString('x2') }))" || exit /b 1
)

cmake -S "%~dp0mod" -B "%~dp0build\mod" -G Ninja -DCMAKE_BUILD_TYPE=Release || exit /b 1
cmake --build "%~dp0build\mod" || exit /b 1

pushd "%~dp0server"
go build -o "%~dp0build\shmp-server.exe" . || (popd & exit /b 1)
popd

echo.
echo built: build\mod\starsky_mp.asi  build\mod\starsky-mp-setup.exe  build\mod\shmp_host.exe  build\shmp-server.exe
