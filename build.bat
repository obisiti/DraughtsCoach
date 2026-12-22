@echo off
setlocal
cd /d "%~dp0"
windres app.rc -O coff -o coach-res.o || exit /b 1
g++ -std=c++17 -O2 -Wall -Wextra -DUNICODE -D_UNICODE -static -s -mwindows -Wl,--stack,16777216 -o DraughtsCoach.exe main.cpp coach-res.o -lgdi32 -luser32 -ldwmapi || exit /b 1
del coach-res.o
echo Built DraughtsCoach.exe
