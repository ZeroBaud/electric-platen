# DJGPP supplies a 32-bit DOS runtime; dependencies are supplied by the builder.
set(CMAKE_SYSTEM_NAME Generic)
set(EP_DOS TRUE CACHE BOOL "Build for native DOS")
set(CMAKE_SYSTEM_PROCESSOR i386)
set(CMAKE_CXX_COMPILER i386-pc-msdosdjgpp-g++)
set(CMAKE_EXECUTABLE_SUFFIX ".exe")
set(CMAKE_CXX_FLAGS_INIT "-march=i386")

# Preprocessed GNU assembly uses the same DJGPP object format and 386 target.
set(CMAKE_ASM_COMPILER i386-pc-msdosdjgpp-gcc)
set(CMAKE_ASM_FLAGS_INIT "-march=i386")
