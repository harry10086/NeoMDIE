@echo off
setlocal enabledelayedexpansion

echo ===================================================
echo   Building and Running NeoMDIE Core Tests (x64)
echo ===================================================

if not exist "tests\bin" mkdir tests\bin

where cl.exe >nul 2>&1
if %errorlevel% neq 0 (
    if exist "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" (
        call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
    ) else if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" (
        for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
            if exist "%%i\VC\Auxiliary\Build\vcvars64.bat" (
                call "%%i\VC\Auxiliary\Build\vcvars64.bat"
            )
        )
    )
)
where cl.exe >nul 2>&1
if %errorlevel% neq 0 (
    echo [ERROR] Failed to initialize Visual Studio build environment!
    exit /b 1
)

cl /nologo /std:c++17 /EHsc /O2 /MT /W3 /utf-8 ^
   /I src ^
   tests\core_tests.cpp ^
   src\core\ShellItem.cpp ^
   src\core\FileSystemWatcher.cpp ^
   src\core\FolderSizeCalculator.cpp ^
   /Fe:tests\bin\core_tests.exe ^
   /Fo:tests\bin\ ^
   /link user32.lib shell32.lib shlwapi.lib ole32.lib advapi32.lib
if errorlevel 1 (
    echo [ERROR] Test compilation failed!
    exit /b 1
)

tests\bin\core_tests.exe
exit /b %errorlevel%
