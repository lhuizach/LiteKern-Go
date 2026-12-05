@echo off
rem LiteKern Go: sign the parents' app and put it at server\family\android\GoFamily.apk.
rem Build it first: bash tools/build-family-app.sh release
rem The first run makes the signing key. Only you type its password; it is saved nowhere.
rem Optional: another key file as the first argument (for trying this script out).
setlocal
set "TOOLS=%USERPROFILE%\android-tools"
for /d %%J in ("%TOOLS%\jdk\jdk-17*") do set "JAVA_HOME=%%J"
set "KS=%TOOLS%\keys\go-family.keystore"
if not "%~1"=="" set "KS=%~1"
set "APP=%~dp0..\server\family\android"
set "IN=%APP%\app\build\outputs\apk\release\app-release-unsigned.apk"
set "OUT=%APP%\GoFamily.apk"
set "SIGNER=%TOOLS%\sdk\build-tools\36.0.0\apksigner.bat"

if not exist "%IN%" echo Nothing to sign yet. Build it first: bash tools/build-family-app.sh release& exit /b 1
for %%K in ("%KS%") do if not exist "%%~dpK" mkdir "%%~dpK"
if not exist "%KS%" echo First time: making the signing key. Choose a password of 6 or more characters and write it down.
if not exist "%KS%" "%JAVA_HOME%\bin\keytool.exe" -genkeypair -keystore "%KS%" -storetype PKCS12 -alias gofamily -keyalg RSA -keysize 3072 -validity 10000 -dname "CN=Go Family"
if not exist "%KS%" echo No key was made, so nothing is signed.& exit /b 1

echo Signing. Type the key's password.
call "%SIGNER%" sign --ks "%KS%" --ks-key-alias gofamily --v4-signing-enabled false --out "%OUT%" "%IN%"
if errorlevel 1 echo Signing failed.& exit /b 1
call "%SIGNER%" verify "%OUT%"
if errorlevel 1 echo The signed file did not check out. Don't share it.& exit /b 1
for %%A in ("%OUT%") do echo Done: %%~fA
echo Keep a copy of the key file somewhere safe: %KS%
