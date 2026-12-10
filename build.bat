@echo off
chcp 65001 > nul
rem MSYS2 UCRT64 g++ + freeglut · GLEW 정적 연결 (실행 파일만 있으면 DLL 없이 실행됨)
cd /d "%~dp0"
set PATH=C:\msys64\ucrt64\bin;%PATH%
g++ -O2 -std=c++17 main.cpp -o bukangi.exe -DFREEGLUT_STATIC -DGLEW_STATIC -static -lfreeglut -lglew32 -lglu32 -lopengl32 -lwinmm -lgdi32
if errorlevel 1 (echo 빌드 실패 & exit /b 1)
echo 빌드 완료: bukangi.exe
