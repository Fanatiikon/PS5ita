cmake_minimum_required(VERSION 3.5)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
endif()

project(PS5ita C ASM)
include("${VITASDK}/share/vita.cmake" REQUIRED)

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wl,-q -Wall -O3 -std=gnu99")
# Leave room after the code segment: vita-elf-create appends data there and fails if the next one is too close.
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,--section-start=.init_array=0x81800000 -Wl,--wrap=inet_pton,--wrap=sceKernelCreateThread,--wrap=vita2d_start_drawing,--wrap=vita2d_swap_buffers")

add_executable(PS5ita src/main.c src/artwork.c src/i18n.c src/notif.c src/release.c src/vpk.c src/pspiso.c src/sysapp.c
  src/val_setup.c src/val_files.S src/taiconfig.c)
# where val_files.S finds Vita Auto Launcher
set_source_files_properties(src/val_files.S PROPERTIES COMPILE_FLAGS "-Wa,-I${CMAKE_SOURCE_DIR}/val/app")
target_link_libraries(PS5ita
  curl ssl crypto zstd webpdemux webp
  vita2d freetype png jpeg bz2 z m pthread
  SceNet_stub SceNetCtl_stub SceSysmem_stub SceKernelModulemgr_stub SceProcessmgr_stub
  SceDisplay_stub SceGxm_stub ScePgf_stub SceCtrl_stub SceCommonDialog_stub SceSysmodule_stub
  ScePromoterUtil_stub SceAudio_stub SceTouch_stub SceAppMgr_stub SceRtc_stub ScePower_stub SceIofilemgr_stub SceLibKernel_stub SceKernelThreadMgr_stub
  SceVshBridge_stub SceShellSvc_stub
  SceAVConfig_stub SceRegistryMgr_stub
  ${CMAKE_SOURCE_DIR}/lib/libValCover_stub_weak.a
)

# These make it a system app, which stays open beside a game, with 74 MB of memory.
set(VITA_MKSFOEX_FLAGS "${VITA_MKSFOEX_FLAGS} -d PARENTAL_LEVEL=1")
set(VITA_MAKE_FSELF_FLAGS "${VITA_MAKE_FSELF_FLAGS} -a 0x2808000000000000")
vita_create_self(eboot.bin PS5ita UNSAFE ATTRIBUTE 0x0E MEMSIZE 0x12800)

# basic/ holds plain artwork, sounds and a free font. To use your own, put them in assets/
# (see README.md). -DASSET_DIR=basic builds the plain version even if assets/ exists.
if(NOT ASSET_DIR)
  if(EXISTS ${CMAKE_SOURCE_DIR}/assets/ui)
    set(ASSET_DIR assets)
  else()
    set(ASSET_DIR basic)
  endif()
endif()
set(A ${CMAKE_SOURCE_DIR}/${ASSET_DIR})
file(GLOB UI_FILES RELATIVE ${A} ${A}/ui/* ${A}/fonts/* ${A}/audio/* ${A}/avatar/* ${A}/certs/*)
set(ASSET_ARGS "")
foreach(f ${UI_FILES})
  # the shimmer pictures are our own, from shimmer/ below
  if(NOT f MATCHES "^ui/r[os][0-9][0-9][.]png$")
    list(APPEND ASSET_ARGS FILE ${A}/${f} assets/${f})
  endif()
endforeach()
file(GLOB SHIMMER_FILES RELATIVE ${CMAKE_SOURCE_DIR}/shimmer ${CMAKE_SOURCE_DIR}/shimmer/*.png)
foreach(f ${SHIMMER_FILES})
  list(APPEND ASSET_ARGS FILE ${CMAKE_SOURCE_DIR}/shimmer/${f} assets/ui/${f})
endforeach()

vita_create_vpk(PS5ita.vpk PS5ITA001 eboot.bin
  VERSION "02.30"
  NAME "PS5ita"
  FILE ${CMAKE_SOURCE_DIR}/sce_sys/livearea/contents/bg.png sce_sys/livearea/contents/bg.png
  FILE ${CMAKE_SOURCE_DIR}/sce_sys/livearea/contents/startup.png sce_sys/livearea/contents/startup.png
  FILE ${CMAKE_SOURCE_DIR}/sce_sys/livearea/contents/template.xml sce_sys/livearea/contents/template.xml
  FILE ${CMAKE_SOURCE_DIR}/sce_sys/icon0.png sce_sys/icon0.png
  ${ASSET_ARGS}
)
