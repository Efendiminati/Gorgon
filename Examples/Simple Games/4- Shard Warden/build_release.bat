@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\Tools\VsDevCmd.bat" -arch=amd64 -no_logo
cd /d C:\Users\EfendEEz\projects\Gorgon
cmake -S . -B build\WindowsTesting || exit /b 1
cmake --build build\WindowsTesting --config Release --target ShardWarden --parallel || exit /b 1
