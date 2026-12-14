@echo off
echo === Building Huffman Server ===

if not exist build mkdir build

gcc -O2 -Wall -o build\huffman_server.exe ^
    server\http_server.c ^
    backend\huffman.c ^
    -lws2_32

if errorlevel 1 (
    echo.
    echo BUILD FAILED. Check errors above.
    exit /b 1
)

echo.
echo BUILD SUCCESSFUL: build\huffman_server.exe
echo Run it with:  build\huffman_server.exe