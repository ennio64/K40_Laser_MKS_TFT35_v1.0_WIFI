@echo off
setlocal
cd /d "%~dp0"
where pio >nul 2>nul
if errorlevel 1 (
  echo ERROR: PlatformIO CLI not found. Install the PlatformIO IDE/CLI first.
  exit /b 1
)
pio run -e MKS_TFT35
if errorlevel 1 (
  echo ERROR: MKS K40 target build failed. Review the compiler output above.
  exit /b 1
)
if not exist ".pio\build\MKS_TFT35\mkstft35.bin" (
  echo ERROR: encrypted mkstft35.bin was not produced by the post-build step.
  exit /b 1
)
echo SUCCESS: .pio\build\MKS_TFT35\mkstft35.bin
endlocal
