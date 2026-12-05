@echo off
rem LiteKern Go: sign the parents' app and put it at server\family\android\GoFamily.apk.
rem Build it first: bash tools/build-family-app.sh release
rem The first run makes the signing key: you choose its password once. It is kept beside the key,
rem encrypted so that only your Windows account can read it, and later runs sign without asking.
rem Keep your own copy of the password too: the saved one is no use on another PC or account.
rem Optional: another key file as the first argument (for trying this script out).
setlocal
set "TOOLS=%USERPROFILE%\android-tools"
for /d %%J in ("%TOOLS%\jdk\jdk-17*") do set "JAVA_HOME=%%J"
set "APP=%~dp0..\server\family\android"
set "KS=%TOOLS%\keys\go-family.keystore"
set "OUT=%APP%\GoFamily.apk"
if not "%~1"=="" set "KS=%~1"
if not "%~1"=="" set "OUT=%~1.apk"
set "PASSFILE=%KS%.pass"
set "IN=%APP%\app\build\outputs\apk\release\app-release-unsigned.apk"
set "SIGNER=%TOOLS%\sdk\build-tools\36.0.0\apksigner.bat"
set "KEYTOOL=%JAVA_HOME%\bin\keytool.exe"

if not exist "%IN%" echo Nothing to sign yet. Build it first: bash tools/build-family-app.sh release& exit /b 1
for %%K in ("%KS%") do if not exist "%%~dpK" mkdir "%%~dpK"
if exist "%KS%" if not exist "%PASSFILE%" goto ask
if not exist "%PASSFILE%" powershell -NoProfile -Command "$a = Read-Host 'Choose a password (6 or more characters)' -AsSecureString; $b = Read-Host 'Type it again' -AsSecureString; $x = [Net.NetworkCredential]::new('', $a).Password; $y = [Net.NetworkCredential]::new('', $b).Password; if ($x -cne $y) { Write-Host 'They do not match. Run it again.'; exit 1 }; if ($x.Length -lt 6) { Write-Host 'Too short. Run it again.'; exit 1 }; $a | ConvertFrom-SecureString | Set-Content -Encoding ascii -LiteralPath $env:PASSFILE"
if not exist "%PASSFILE%" echo No password was saved, so nothing is signed.& exit /b 1

rem The saved password reaches keytool and apksigner through a variable of that one PowerShell, never as text on screen.
powershell -NoProfile -Command "$s = Get-Content -LiteralPath $env:PASSFILE | ConvertTo-SecureString; if (-not $s) { exit 1 }; $env:GF_PASS = [Net.NetworkCredential]::new('', $s).Password; if (-not (Test-Path -LiteralPath $env:KS)) { Write-Host 'Making the signing key.'; & $env:KEYTOOL -genkeypair -keystore $env:KS -storetype PKCS12 -alias gofamily -keyalg RSA -keysize 3072 -validity 10000 -dname 'CN=Go Family' -storepass:env GF_PASS; if ($LASTEXITCODE) { exit 1 } }; & $env:SIGNER sign --ks $env:KS --ks-key-alias gofamily --ks-pass env:GF_PASS --v4-signing-enabled false --out $env:OUT $env:IN; exit $LASTEXITCODE"
if errorlevel 1 echo Signing failed.& exit /b 1
goto check

:ask
echo Signing. Type the key's password.
call "%SIGNER%" sign --ks "%KS%" --ks-key-alias gofamily --v4-signing-enabled false --out "%OUT%" "%IN%"
if errorlevel 1 echo Signing failed.& exit /b 1

:check
call "%SIGNER%" verify "%OUT%"
if errorlevel 1 echo The signed file did not check out. Don't share it.& exit /b 1
for %%A in ("%OUT%") do echo Done: %%~fA
echo Keep a copy of the key file and its password somewhere safe: %KS%
