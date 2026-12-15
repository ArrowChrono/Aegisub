@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem Never clear a previous mirror or mix it with a new download.
mkdir "%~dp0output" || (
    echo Cannot create output. Move any existing output aside before retrying. 1>&2
    exit /b 1
)
pushd "%~dp0output" || exit /b 1
perl "..\aegisub_convert_docs.pl"
set "result=%errorlevel%"
popd
exit /b %result%
