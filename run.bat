@echo off
set "PATH=C:\msys64\ucrt64\bin;%PATH%"
g++ -std=c++26 -O2 main.cpp -o a.exe -static -lstdc++exp -lraylib -l:libglfw3.dll.a -lopengl32 -lgdi32 -lwinmm
if errorlevel 1 exit /b %errorlevel%
copy /Y "C:\msys64\ucrt64\bin\glfw3.dll" "glfw3.dll" >nul
a.exe
