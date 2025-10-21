IC-2100H Control Center - Visual Studio Project
-------------------------------------------------
Files:
- main.cpp        : Win32 GUI app using civ.h/civ.cpp for CI-V communication
- civ.h, civ.cpp  : CI-V helper functions (open/close port, read/write VFO, memory stubs)
- resource.rc     : minimal dialog resource (Input)
- icom.bmp        : (NOT INCLUDED) place your background BMP here

How to build:
1. Open the provided .sln in Visual Studio 2017/2019/2022.
2. Add the files to the project if necessary.
3. Place your 'icom.bmp' into the project's working directory (where the .exe runs).
4. Build and run.

Notes:
- The project uses standard Win32 APIs (CreateFile, ReadFile, WriteFile) to communicate over COM ports.
- Memory channel read/write commands are model-specific on some Icom radios. civ.cpp contains reasonable default attempts (0x17/0x18), but you should verify against the IC-2100H CI-V manual. If you want I will implement model-specific memory parsing.
- Ensure the radio's CI-V baud rate and CI-V transceive settings are correct (usually 9600 bps).
- This is a base implementation. For production, add robust error handling and UI polish.
