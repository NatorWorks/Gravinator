Cross build on Ubuntu 24.04 with `g++-mingw-w64-x86-64-posix`, `nsis`, `ninja-build` and the host tools of Qt 6.4.2 (`qt6-base-dev`, `libqt6svg6-dev`).

1. Build qtbase, qtsvg and qtimageformats v6.4.2 from https://github.com/qt statically (`-DBUILD_SHARED_LIBS=OFF -DQT_QMAKE_TARGET_MKSPEC=win32-g++ -DQT_HOST_PATH=/usr`, options: no OpenGL, no ICU, no OpenSSL, Schannel on).
2. `cmake -S . -B build-win -G Ninja -DCMAKE_TOOLCHAIN_FILE=<qt>/lib/cmake/Qt6/qt.toolchain.cmake -DCMAKE_PREFIX_PATH=<qt> -DQT_HOST_PATH=/usr -DCMAKE_BUILD_TYPE=Release && ninja -C build-win`
3. `makensis -DVERSION=1.1.3 -DVERSION4=1.1.3.0 -DEXE=<gravinator.exe> -DOUT=<setup.exe> packaging/windows/installer.nsi`
