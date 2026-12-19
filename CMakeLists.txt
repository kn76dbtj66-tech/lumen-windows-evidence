cmake_minimum_required(VERSION 3.20)
project(lumen_windows_evidence CXX)
# Perf-budget checks in tests are calibrated for optimized builds; the CI
# workflow configures plain Ninja with no build type, so default to Release
# (MSVC /O2) instead of an unoptimized build that fails perf budgets.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
  add_compile_options(/utf-8 /permissive- /EHsc /W3 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_CRT_SECURE_NO_WARNINGS /D_SCL_SECURE_NO_WARNINGS /D_USE_MATH_DEFINES)
  # Diagnostic: surface MSVC error lines as Actions annotations (job log
  # needs auth, annotations do not). Remove once chunk builds are green.
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/cl_wrap.py")
    set(CMAKE_CXX_COMPILER_LAUNCHER python "${CMAKE_CURRENT_SOURCE_DIR}/tools/cl_wrap.py")
    set(CMAKE_CXX_LINKER_LAUNCHER python "${CMAKE_CURRENT_SOURCE_DIR}/tools/cl_wrap.py")
  endif()
endif()
include_directories(include)
enable_testing()

# Windows evidence subset: foundation + gate modules plus every additional
# module under src/ that builds standalone as C++20 with no Qt/POSIX-only
# dependency and ships tests/<module>/main.cpp. One static library per
# module; each test links only its dependency closure.
#
# LUMEN_EVIDENCE_CHUNK (0..LUMEN_EVIDENCE_CHUNKS-1, empty = all) selects an
# interleaved slice of modules to test, pulling in only their dependency
# closure as libraries. CI runs the chunks as parallel matrix jobs so one
# module's MSVC failure cannot block evidence for the rest.
set(LUMEN_EVIDENCE_CHUNK "2" CACHE STRING "Chunk index to build/test, empty = all")
set(LUMEN_EVIDENCE_CHUNKS 6 CACHE STRING "Number of chunks")
set(MODULES_ALL
 a11ydata a11yinter a11yrobust adaptmap adaptune ai aihgate annotate appendlog arm64pi artdiag 
 artdisc asrmodel asrpipe assets attrdata audback auddata audinter audio audio10 audio11 audio12 
 audio13 audio14 audio15 audio16 audio17 audio18 audio19 audio20 audio21 audio22 audio3 audio4 
 audio5 audio6 audio7 audio8 audio9 audiocap audiomod audioroute auditui audrobust autoconf 
 autodirector autoe2e autoupdate beam2d beams beatdata beatinter beatrobust biasaudit blinddiff 
 calib camdir camera_ai camfail camprivacy camstage camview captureback capturemod captureval 
 capxport ccfeat chgdata cigate cimatrix cloudsync cmd2 cmd3 cmddata color color10 color11 color12 
 color13 color14 color15 color16 color17 color18 color19 color2 color20 color21 color22 color3 
 color4 color5 color6 color7 color8 color9 cond convcore convdata converse converse10 converse11 
 converse12 converse13 converse14 converse15 converse16 converse17 converse18 converse19 converse2 
 converse20 converse21 converse22 converse23 converse24 converse25 converse26 converse3 converse4 
 converse5 converse6 converse7 converse8 converse9 conveval convhelp convinter convmem convplan 
 convrobust convsafety convui copdata copilot copilotact copinter copmem coprobust core core10 
 core11 core14 core15 core16 core17 core18 core19 core2 core21 core23 core26 core27 core28 core29 
 core3 core30 core31 core32 core4 core5 core7 core8 core9 crashdump cuedata cueedit cueguard 
 cueinter cuelistinter cuelistrobust cuereh cuerobust curves datainter datarobust datasplit 
 depthclose depthgate depthsec diag2 diagdata diaginter diagrobust dirdata director10 director11 
 director12 director13 director14 director15 director16 director17 director18 director19 director2 
 director20 director3 director4 director5 director6 director7 director8 director9 dirinter dirlite 
 dirlog dirrobust dragdrop drvmat engine envelope evidata execinter execrobust explain failover 
 filedlg fix10 fix11 fix12 fix13 fix14 fix15 fix16 fix17 fix18 fix19 fix2 fix20 fix3 fix3d fix4 
 fix5 fix6 fix7 fix8 fix9 fixbench fixdata fiximport fixinter fixmodel fixrobust fixtures fprob 
 fstudio fuzzqa fx10 fx11 fx12 fx13 fx14 fx15 fx16 fx17 fx18 fx19 fx2 fx20 fx3 fx4 fx5 fx6 fx7 fx8 
 fx9 fxab fxcredata fxdata fxinter fxlib fxnodeinter fxnoderobust fxpack fxprev fxrobust fxstop 
 genvis geomimp glossary gltfimp gobo govdata govinter govrobust gpiobtn hal hal10 hal11 hal12 
 hal13 hal14 hal15 hal16 hal17 hal18 hal19 hal2 hal20 hal3 hal4 hal5 hal6 hal7 hal8 hal9 haze help 
 hidpi histdata histdiff history2 hotplug i18n instgate interchg keymap kioskhead kioskpi largeshow 
 lasersim latcal latency led10 led11 led12 led13 led14 led15 led16 led17 led18 led19 led2 led20 
 led21 led22 led23 led24 led25 led26 led3 led4 led5 led6 led7 led8 led9 leddata ledinter ledrobust 
 ledvideo libpack licdata lightpool lightui linpack lockui logview lookscore loopdiag macevidence 
 macinter macpack macrobust macrodata macrorec mcp3 mcpdata mcpinter mcprobust media10 media11 
 media12 media13 media14 media15 media16 media17 media18 media19 media2 media20 media21 media22 
 media23 media24 media3 media4 media5 media6 media7 media8 media9 microgate midi midisurf modelswap 
 modules msvcgate mtc mtcdec multibreak multiop musicfeat net2 netdata nethotplug netinter netop 
 netred netrobust netsync notify onboard opt3 optchain opticdata optinter optrobust oscmap outdata 
 outinter outrobust override paldata palette palinter palrobust paper paper2 paperwork parity 
 patch2 patch3 patchdata patchinter patchrobust perfbudget perfgate perfprofile phaserinter 
 phaserrobust piarm pibench piboot pievidence pigpu pisoak pisync play10 play11 play12 play13 
 play14 play15 play16 play17 play18 play19 play2 play20 play21 play22 play23 play3 play4 play5 
 play6 play7 play8 play9 playback2 playdata playinter playrobust plugin plugin2 portdata portinter 
 portrobust presetpack prism profoverlay prog10 prog11 prog12 prog13 prog14 prog15 prog16 prog17 
 prog18 prog19 prog2 prog20 prog21 prog22 prog23 prog24 prog25 prog3 prog4 prog5 prog6 prog7 prog8 
 prog9 progdata proginter progrobust progview projinter projrobust provgate qtgate qualit recent 
 rehearse rehmark relgate reliability relmat remfocus renbench render2 renexp repair repro resmat 
 revdata rigcheck robust rofs runharvest sacnrx safegate safety2 scene3d sched schedpl scripting 
 security selsync sessave setdata shelldata shellinter shellrobust show showdata showdiff showinter 
 showlock showmerge showready showrobust showsync signrep situation soakgate soakpi sqlstore 
 stage10 stage11 stage12 stage13 stage14 stage15 stage16 stage17 stage18 stage19 stage2 stage20 
 stage21 stage3 stage4 stage5 stage6 stage7 stage8 stage9 stageassets stagecam stagecap 
 stagecapture stagedata stageinter stagerobust strobe strobeui studiodata suggest surface surface2 
 surfmap talkdata talkplan taxonomy tccue tcdata tcdrift tcinter tcrobust teach teach2 teachdata 
 teachinter teachrobust testdata testinter themes thermal timecode tledit touchgest touchpi track 
 trackstruct trigger unimap updroll usbaudpi usbupd userdata usrinter usrrobust venue venuedata 
 venueinter venuerobust videng video2 videodata vidinter vidrobust vidshare viewports viz2 vocal 
 voice voiceconv voiceui warp wavetl windata winevid winevidence wininter winqa winrobust winstall 
 winuia workspace xchgdata xchginter xchgrobust )
set(DEPS_audio4 audio3)
set(DEPS_camera_ai audio modules)
set(DEPS_cmd3 cmd2)
set(DEPS_color10 color color2)
set(DEPS_color11 color color2 color3)
set(DEPS_color12 color)
set(DEPS_color13 color)
set(DEPS_color14 color)
set(DEPS_color15 color)
set(DEPS_color16 color)
set(DEPS_color17 color)
set(DEPS_color18 color)
set(DEPS_color19 color)
set(DEPS_color2 color)
set(DEPS_color20 color)
set(DEPS_color21 color)
set(DEPS_color22 color)
set(DEPS_color3 color color2)
set(DEPS_color4 color color2 color3)
set(DEPS_color5 color color2)
set(DEPS_color6 color color2 color3)
set(DEPS_color7 color color2 color3)
set(DEPS_color8 color color2)
set(DEPS_color9 color color2)
set(DEPS_converse copilot engine)
set(DEPS_converse2 converse)
set(DEPS_converse3 converse2 perfprofile)
set(DEPS_core10 core)
set(DEPS_core11 core)
set(DEPS_core14 core)
set(DEPS_core15 core)
set(DEPS_core16 core)
set(DEPS_core17 core)
set(DEPS_core18 core)
set(DEPS_core19 core)
set(DEPS_core2 core)
set(DEPS_core21 core)
set(DEPS_core23 core)
set(DEPS_core26 core)
set(DEPS_core27 core)
set(DEPS_core28 core)
set(DEPS_core29 core)
set(DEPS_core3 core core2)
set(DEPS_core30 core)
set(DEPS_core31 core)
set(DEPS_core32 core)
set(DEPS_core4 core)
set(DEPS_core5 core)
set(DEPS_core7 core)
set(DEPS_core8 core)
set(DEPS_core9 core)
set(DEPS_diag2 core)
set(DEPS_director10 director9)
set(DEPS_director11 director10)
set(DEPS_director12 director11)
set(DEPS_director13 director12)
set(DEPS_director14 director13)
set(DEPS_director15 director14)
set(DEPS_director16 director15)
set(DEPS_director17 director16)
set(DEPS_director18 director17)
set(DEPS_director19 director18)
set(DEPS_director20 director19)
set(DEPS_director3 director2)
set(DEPS_director4 director3)
set(DEPS_director5 director4)
set(DEPS_director6 director5)
set(DEPS_director7 director6)
set(DEPS_director8 director7)
set(DEPS_director9 director8)
set(DEPS_engine ai audio core)
set(DEPS_fix2 fixtures)
set(DEPS_fix3 fix2 fixtures)
set(DEPS_fix4 fix2 fixtures)
set(DEPS_fix5 fix2 fixtures)
set(DEPS_fix6 fixtures)
set(DEPS_fix7 fixtures)
set(DEPS_fprob audio9)
set(DEPS_fstudio modules)
set(DEPS_fx10 fx9)
set(DEPS_fx11 fx10)
set(DEPS_fx12 fx11)
set(DEPS_fx13 fx12)
set(DEPS_fx14 fx13)
set(DEPS_fx15 fx14)
set(DEPS_fx16 fx15)
set(DEPS_fx17 fx16)
set(DEPS_fx18 fx17)
set(DEPS_fx19 fx18)
set(DEPS_fx20 fx19)
set(DEPS_fx4 fx2)
set(DEPS_fx5 fx2 fx3 fx4)
set(DEPS_fx6 fx2 fx3)
set(DEPS_fx7 fx2 fx3)
set(DEPS_fx8 fx2 fx3)
set(DEPS_fx9 fx8)
set(DEPS_hal10 hal2)
set(DEPS_hal11 hal2)
set(DEPS_hal12 hal2)
set(DEPS_hal13 hal2)
set(DEPS_hal14 hal2)
set(DEPS_hal15 hal2)
set(DEPS_hal16 hal2)
set(DEPS_hal17 hal2)
set(DEPS_hal18 hal2)
set(DEPS_hal19 hal2)
set(DEPS_hal2 hal)
set(DEPS_hal20 hal2)
set(DEPS_hal3 hal hal2)
set(DEPS_hal4 hal hal2)
set(DEPS_hal5 hal hal2)
set(DEPS_hal6 hal hal2)
set(DEPS_hal7 hal hal2)
set(DEPS_hal8 hal2)
set(DEPS_hal9 hal2)
set(DEPS_i18n core)
set(DEPS_mcp3 core security)
set(DEPS_media10 ledvideo)
set(DEPS_media11 ledvideo)
set(DEPS_media12 ledvideo)
set(DEPS_media13 ledvideo)
set(DEPS_media14 ledvideo)
set(DEPS_media15 ledvideo)
set(DEPS_media16 ledvideo)
set(DEPS_media17 ledvideo)
set(DEPS_media18 ledvideo)
set(DEPS_media19 ledvideo)
set(DEPS_media2 ledvideo)
set(DEPS_media21 ledvideo)
set(DEPS_media22 ledvideo)
set(DEPS_media23 ledvideo)
set(DEPS_media3 media2)
set(DEPS_media4 ledvideo media2)
set(DEPS_media5 ledvideo)
set(DEPS_media6 ledvideo)
set(DEPS_media7 ledvideo)
set(DEPS_media8 ledvideo)
set(DEPS_media9 ledvideo)
set(DEPS_modules core)
set(DEPS_opt3 modules)
set(DEPS_paper2 core paperwork)
set(DEPS_paperwork core)
set(DEPS_patch2 core)
set(DEPS_patch3 patch2)
set(DEPS_play10 playback2)
set(DEPS_play11 playback2)
set(DEPS_play12 playback2)
set(DEPS_play13 playback2)
set(DEPS_play14 playback2)
set(DEPS_play15 playback2)
set(DEPS_play16 playback2)
set(DEPS_play17 playback2)
set(DEPS_play18 playback2)
set(DEPS_play19 playback2)
set(DEPS_play2 playback2)
set(DEPS_play20 playback2)
set(DEPS_play21 playback2)
set(DEPS_play22 playback2)
set(DEPS_play23 playback2)
set(DEPS_play3 play2 playback2)
set(DEPS_play4 playback2)
set(DEPS_play5 playback2)
set(DEPS_play6 playback2)
set(DEPS_play7 playback2)
set(DEPS_play8 playback2)
set(DEPS_play9 playback2)
set(DEPS_plugin2 plugin)
set(DEPS_prog10 prog9)
set(DEPS_prog11 prog10)
set(DEPS_prog12 prog11)
set(DEPS_prog13 prog12)
set(DEPS_prog14 prog13)
set(DEPS_prog15 prog14)
set(DEPS_prog16 prog15)
set(DEPS_prog17 prog16)
set(DEPS_prog18 prog17)
set(DEPS_prog19 prog18)
set(DEPS_prog20 prog19)
set(DEPS_prog21 prog20)
set(DEPS_prog22 prog21)
set(DEPS_prog23 prog22)
set(DEPS_prog24 prog23)
set(DEPS_prog25 prog24)
set(DEPS_prog3 prog2)
set(DEPS_prog4 core prog3)
set(DEPS_prog5 prog4)
set(DEPS_prog6 prog5)
set(DEPS_prog7 prog6)
set(DEPS_prog8 prog7)
set(DEPS_prog9 prog8)
set(DEPS_render2 modules stage2)
set(DEPS_stage10 modules)
set(DEPS_stage11 modules)
set(DEPS_stage12 modules)
set(DEPS_stage13 modules)
set(DEPS_stage14 modules)
set(DEPS_stage15 modules)
set(DEPS_stage16 modules)
set(DEPS_stage17 modules)
set(DEPS_stage18 modules)
set(DEPS_stage19 modules)
set(DEPS_stage2 fixtures modules)
set(DEPS_stage20 modules)
set(DEPS_stage21 modules)
set(DEPS_stage3 modules stage2)
set(DEPS_stage4 modules stage2)
set(DEPS_stage5 modules stage2 stage4)
set(DEPS_stage6 modules)
set(DEPS_stage7 modules)
set(DEPS_stage8 modules)
set(DEPS_stage9 modules)
set(DEPS_stagecam core modules render2 stage2)
set(DEPS_stagecapture core modules)
set(DEPS_surface show)
set(DEPS_surface2 surface)
set(DEPS_teach core)
set(DEPS_teach2 teach)
set(DEPS_video2 show)
set(DEPS_viz2 modules render2)
set(DEPS_workspace core)

set(TEST_MODULES "")
set(_idx 0)
foreach(m IN LISTS MODULES_ALL)
  if(LUMEN_EVIDENCE_CHUNK STREQUAL "")
    list(APPEND TEST_MODULES ${m})
  else()
    math(EXPR _chunk "${_idx} % ${LUMEN_EVIDENCE_CHUNKS}")
    if(_chunk EQUAL LUMEN_EVIDENCE_CHUNK)
      list(APPEND TEST_MODULES ${m})
    endif()
  endif()
  math(EXPR _idx "${_idx} + 1")
endforeach()
set(MODULES ${TEST_MODULES})
set(_changed TRUE)
while(_changed)
  set(_changed FALSE)
  foreach(m IN LISTS MODULES)
    foreach(d IN LISTS DEPS_${m})
      if(NOT d IN_LIST MODULES)
        list(APPEND MODULES ${d})
        set(_changed TRUE)
      endif()
    endforeach()
  endforeach()
endwhile()

foreach(m IN LISTS MODULES)
  file(GLOB SRC_${m} src/${m}/*.cpp)
  add_library(lumen_${m} STATIC ${SRC_${m}})
  if(DEFINED DEPS_${m})
    foreach(d IN LISTS DEPS_${m})
      target_link_libraries(lumen_${m} PUBLIC lumen_${d})
    endforeach()
  endif()
endforeach()

# Winsock users (guarded _WIN32 branches in hal/net2).
if(WIN32)
  foreach(m IN ITEMS hal net2)
    if(TARGET lumen_${m})
      target_link_libraries(lumen_${m} PUBLIC ws2_32)
    endif()
  endforeach()
endif()

foreach(m IN LISTS TEST_MODULES)
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/${m}/main.cpp)
    add_executable(test_${m} tests/${m}/main.cpp)
    target_link_libraries(test_${m} PRIVATE lumen_${m})
    add_test(NAME ${m} COMMAND test_${m})
  endif()
endforeach()
if(LUMEN_EVIDENCE_CHUNK STREQUAL "" OR LUMEN_EVIDENCE_CHUNK EQUAL 0)
  foreach(d IN ITEMS core fixtures modules ai)
    if(NOT TARGET lumen_${d})
      file(GLOB SRC_${d} src/${d}/*.cpp)
      add_library(lumen_${d} STATIC ${SRC_${d}})
    endif()
  endforeach()
  add_executable(test_catalog tests/catalog/main.cpp)
  target_link_libraries(test_catalog PRIVATE lumen_fixtures lumen_core lumen_modules lumen_ai)
  add_test(NAME catalog COMMAND test_catalog)
endif()
foreach(t IN ITEMS ai fixtures catalog i18n engine teach)
  if(TEST ${t})
    set_tests_properties(${t} PROPERTIES WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
  endif()
endforeach()

# Diagnostic: surface failing ctest output as Actions annotations.
if(MSVC AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_wrap.py")
  get_property(_all_tests DIRECTORY PROPERTY TESTS)
  foreach(t IN LISTS _all_tests)
    set_tests_properties(${t} PROPERTIES CROSSCOMPILING_EMULATOR
      "python;${CMAKE_CURRENT_SOURCE_DIR}/tools/test_wrap.py")
  endforeach()
endif()
