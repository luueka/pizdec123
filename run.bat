@echo off
set "PATH=C:\msys64\ucrt64\bin;%PATH%"
gcc -std=c23 -O2 -w -c purr_bridge.c -I "purr-windows-x64\include" -o purr_bridge.o
if errorlevel 1 exit /b %errorlevel%
g++ -std=c++26 -O2 main.cpp purr_bridge.o -o a.exe -static -lstdc++exp -lraylib -l:libglfw3.dll.a -L "purr-windows-x64\lib\native" -L "purr-windows-x64\lib\editor" -lpurr_platform -lengine -lopengl32 -lgdi32 -lwinmm -lws2_32 -lbcrypt -lshlwapi -lole32 -luser32 -lkernel32 -ladvapi32 -liphlpapi -lsecur32 -lcrypt32
if errorlevel 1 exit /b %errorlevel%
copy /Y "C:\msys64\ucrt64\bin\glfw3.dll" "glfw3.dll" >nul
a.exe
