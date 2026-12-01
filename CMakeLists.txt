cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
  else()
    message(FATAL_ERROR "VITASDK non definito")
  endif()
endif()

project(MiaMusica C)
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

set(VITA_APP_NAME "Mia Musica")
set(VITA_TITLEID  "MIAM00001")
set(VITA_VERSION  "01.00")

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wl,-q -O2 -std=gnu99 -Wno-unused-function")
include_directories(${CMAKE_SOURCE_DIR})

add_executable(${PROJECT_NAME}.elf main.c)

# Usa solo le librerie stub presenti nell'SDK installato (i nomi cambiano tra versioni)
set(CANDIDATES SceDisplay_stub SceCtrl_stub SceAudio_stub SceLibKernel_stub SceSysmem_stub
               SceThreadmgr_stub SceKernelThreadMgr_stub SceIofilemgr_stub SceProcessmgr_stub)
set(LIBS "")
foreach(lib ${CANDIDATES})
  if(EXISTS "$ENV{VITASDK}/arm-vita-eabi/lib/lib${lib}.a")
    list(APPEND LIBS ${lib})
  endif()
endforeach()
target_link_libraries(${PROJECT_NAME}.elf ${LIBS} m)

vita_create_self(${PROJECT_NAME}.self ${PROJECT_NAME}.elf UNSAFE)
vita_create_vpk(${PROJECT_NAME}.vpk ${VITA_TITLEID} ${PROJECT_NAME}.self
  VERSION ${VITA_VERSION}
  NAME ${VITA_APP_NAME}
  FILE icon0.png sce_sys/icon0.png
  FILE template.xml sce_sys/livearea/contents/template.xml
  FILE bg0.png sce_sys/livearea/contents/bg0.png
  FILE startup.png sce_sys/livearea/contents/startup.png
  FILE font_s.bin font_s.bin
  FILE font_l.bin font_l.bin
)
