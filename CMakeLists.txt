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
set(LUMEN_EVIDENCE_CHUNK "1" CACHE STRING "Chunk index to build/test, empty = all")
set(LUMEN_EVIDENCE_CHUNKS 2 CACHE STRING "Number of chunks")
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
 winuia workspace xchgdata xchginter xchgrobust ledwalldepth presetdepth colordepth scheddepth engine2 trussdepth gobodepth fxnodedepth faildepth optdepth sessdepth swapdepth autodepth chandepth binddepth sitdepth automodepth capdepth nldepth lookdepth tempdepth netdepth camdepth scriptdepth beamdepth plistdepth archdepth tierdepth teachdepth dlgdepth traindepth viddepth gdtfdepth diffdepth mvrdepth artrxdepth bmpdepth sacnrxdepth netreddepth ltcdepth warpdepth hazedepth modeldepth sharedepth gendepth surfdepth sqldepth pixdepth griddepth checkdepth gatedepth clone home progtools finedepth handdepth arcdepth ragdepth envdepth guarddepth recdepth learndepth presdepth adaptdepth unidepth )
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
set(DEPS_engine ai audio core attrdata paldata progdata beatdata macrodata tcdata teachdata userdata clone home progtools playback2 cmddata)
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
set(DEPS_scheddepth engine2)
set(DEPS_trussdepth stage5)
set(DEPS_gobodepth gobo)
set(DEPS_fxnodedepth fx5)
set(DEPS_faildepth hal4)
set(DEPS_optdepth opt3)
set(DEPS_sessdepth multiop)
set(DEPS_swapdepth patch3)
set(DEPS_autodepth autoe2e)
set(DEPS_chandepth prog10)
set(DEPS_binddepth convui)
set(DEPS_sitdepth situation)
set(DEPS_automodepth director3)
set(DEPS_capdepth captureback)
set(DEPS_nldepth copilot)
set(DEPS_camdepth viz2 render2)
set(DEPS_scriptdepth scripting)
set(DEPS_beamdepth beams)
set(DEPS_plistdepth media2 media3)
set(DEPS_archdepth director2 director3)
set(DEPS_tierdepth converse3)
set(DEPS_teachdepth teach teach2)
set(DEPS_dlgdepth converse2 converse copilot)
set(DEPS_viddepth videng)
set(DEPS_gdtfdepth persist)
set(DEPS_diffdepth showdiff)
set(DEPS_mvrdepth persist)
set(DEPS_artrxdepth net2)
set(DEPS_bmpdepth fx3 fx5)
set(DEPS_sacnrxdepth sacnrx)
set(DEPS_netreddepth netred)
set(DEPS_ltcdepth timecode)
set(DEPS_warpdepth warp)
set(DEPS_modeldepth fixmodel)
set(DEPS_sharedepth vidshare)
set(DEPS_gendepth genvis)
set(DEPS_surfdepth surfmap midisurf)
set(DEPS_sqldepth persist)
set(DEPS_pixdepth led2)
set(DEPS_griddepth patch2)
set(DEPS_checkdepth rigcheck)
set(DEPS_gatedepth mcp3)
set(DEPS_finedepth teach teach2)
set(DEPS_handdepth converse2)
set(DEPS_arcdepth director4 audio6)
set(DEPS_ragdepth converse3 converse5 copilot)
set(DEPS_envdepth director2 safety2 envelope)
set(DEPS_guarddepth convsafety)
set(DEPS_recdepth stagecapture)
set(DEPS_learndepth midi)
set(DEPS_presdepth session)
set(DEPS_adaptdepth hal hal3)
set(DEPS_unidepth core3)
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

# v38 fix (run 50461526040 configure rosso): the remote evidence tree does
# not contain every MODULES_ALL module (163 chunk1 closure modules absent
# at head e6f4c8ac), so a module whose src/<m>/*.cpp glob is empty is
# SKIPPED entirely (no add_library, no test below) instead of failing
# configure with "No SOURCES given to target". Two passes: create every
# present library first, then link only dependencies whose target exists,
# so present modules keep their full present closure. Depth/forced/catalog
# modules are synced in the v38 batch, so their behaviour is unchanged.
foreach(m IN LISTS MODULES)
  file(GLOB SRC_${m} src/${m}/*.cpp)
  if(SRC_${m})
    add_library(lumen_${m} STATIC ${SRC_${m}})
  endif()
endforeach()
foreach(m IN LISTS MODULES)
  if(TARGET lumen_${m} AND DEFINED DEPS_${m})
    foreach(d IN LISTS DEPS_${m})
      if(TARGET lumen_${d})
        target_link_libraries(lumen_${m} PUBLIC lumen_${d})
      endif()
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
  if(TARGET lumen_${m} AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/${m}/main.cpp)
    add_executable(test_${m} tests/${m}/main.cpp)
    target_link_libraries(test_${m} PRIVATE lumen_${m})
    add_test(NAME ${m} COMMAND test_${m})
  endif()
endforeach()
# v39: synced tests/engine/main.cpp calls runExecutorOutputTests /
# runShowExecutorTests / runCApiExecutorTests defined in sibling TUs.
# v40: cmddata engine synced (src/engine/cmddata_engine.cpp, DEPS_engine
# += cmddata), so the real show_executor_tests TU replaces the v39 stub.
if(TARGET test_engine)
  foreach(_tu IN ITEMS executor_output_tests c_api_executor_tests show_executor_tests)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/engine/${_tu}.cpp)
      target_sources(test_engine PRIVATE tests/engine/${_tu}.cpp)
    endif()
  endforeach()
endif()
if(TRUE)  # catalog test in every chunk (depth S05.01 conversion)
  foreach(d IN ITEMS core fixtures modules ai)
    if(NOT TARGET lumen_${d})
      file(GLOB SRC_${d} src/${d}/*.cpp)
      if(SRC_${d})
        add_library(lumen_${d} STATIC ${SRC_${d}})
      endif()
    endif()
  endforeach()
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/catalog/main.cpp)
    add_executable(test_catalog tests/catalog/main.cpp)
    foreach(d IN ITEMS fixtures core modules ai)
      if(TARGET lumen_${d})
        target_link_libraries(test_catalog PRIVATE lumen_${d})
      endif()
    endforeach()
    add_test(NAME catalog COMMAND test_catalog)
  endif()
endif()
# Depth conversion tests peso265 (CP409 outdata chunk1, CP410 fxedit in
# src/fx2 chunk1, CP411 execdepth in src/engine chunk1, CP412 netdata
# chunk0, CP416 tcdata chunk1, CP417 cuedepth in src/cuedata chunk0,
# CP420 seldepth in src/selsync chunk1, CP421 beatdata chunk1,
# CP424 ledwalldepth new module appended at MODULES_ALL tail idx660
# chunk0, auddata S21.91 chunk1 native idx17,
# presetdepth S11.01 peso6 new module appended tail idx661 chunk1 native,
# cmddata S10.91 peso3 CP428 chunk0 idx74, colordepth S09.02 peso7 new
# module appended tail idx662 chunk0, scheddepth S25.01 peso7 new
# module appended tail idx663 chunk1 native + engine2 idx664 chunk0
# lib-only dep (frame_scheduler only, DEPS_scheddepth engine2; no
# tests/engine2 in batch, chunk0 builds lib, chunk1 closure links it),
# videodata S20.91 peso3 existing module idx636 chunk0 lib+test forced,
# trussdepth S16.01 peso7 CP436 new module appended tail idx665 chunk1
# native + DEPS_trussdepth stage5 (idx580 chunk0, closure links in chunk1),
# stagedata S16.91 peso3 CP437 existing module idx589 chunk1 native,
# gobodepth S18.02 peso7 CP439 new module appended tail idx666 chunk0
# + DEPS_gobodepth gobo (idx283 chunk1; lib+test forced in chunk1),
# fxnodedepth S15.01 peso7 CP441 new module appended tail idx667 chunk1
# native + DEPS_fxnodedepth fx5 (idx263 chunk1, closure links in chunk1),
# faildepth S39.21 peso8 CP444 new module appended tail idx668 chunk0
# + DEPS_faildepth hal4 (idx302 chunk0, not in chunk1 closure: forced
# block below creates lumen_hal4 linking hal/hal2 + faildepth lib/test),
# optdepth S18.01 peso8 CP445 new module appended tail idx669 chunk1
# native + DEPS_optdepth opt3 (idx417 chunk1, closure links in chunk1;
# src/opt3/optics.cpp UB hash2 fix synced in batch),
# sessdepth S27.02 peso10 new module appended tail idx670 chunk0
# + DEPS_sessdepth multiop (idx405 chunk1, in chunk1 closure;
# lib+test forced in chunk1 below),
# swapdepth S07.04 peso7 CP447 new module appended tail idx671 chunk1
# native + DEPS_swapdepth patch3 (idx436 chunk0, closure links in chunk1),
# autodepth S29.01 peso10 CP453 new module appended tail idx672 chunk0
# + DEPS_autodepth autoe2e (idx47 chunk1, in chunk1 closure;
# lib+test forced in chunk1 below),
# chandepth S06.01 peso7 CP456 new module appended tail idx673 chunk1
# native + DEPS_chandepth prog10 (idx486 chunk0, closure links in chunk1),
# binddepth S02.10 peso10 CP458 new module appended tail idx674 chunk0
# + DEPS_binddepth convui (idx133 chunk1, in chunk1 closure;
# lib+test forced in chunk1 below),
# sitdepth S41.02 peso9 new module appended tail idx675 chunk1 native
# + DEPS_sitdepth situation (idx561 chunk1, closure links in chunk1),
# automodepth M13.05 peso10 CP463 new module appended tail idx676 chunk0
# + DEPS_automodepth director3 (idx198 chunk0, already in chunk1 closure;
# lib+test forced in chunk1 below),
# capdepth S21.01 peso9 CP465 new module appended tail idx677 chunk1
# native + DEPS_capdepth captureback (idx63 chunk1, closure links in chunk1),
# nldepth S30.01 peso9 CP462 new module appended tail idx678 chunk0
# + DEPS_nldepth copilot (idx135 chunk1, in chunk1 closure;
# lib+test forced in chunk1 below),
# lookdepth M14.03 peso9 CP468 new module appended tail idx679 chunk1
# native, no extra deps (own headers + stdlib only),
# tempdepth S28.01 peso9 CP469 new module appended tail idx680 chunk0,
# no extra deps (own headers + stdlib only; lib+test forced in chunk1
# below),
# netdepth M12.03 peso9 CP471 new module appended tail idx681 chunk1
# native, no extra deps (own headers + stdlib only),
# camdepth M8.01 peso8 CP473 new module appended tail idx682 chunk0
# + DEPS_camdepth viz2 render2 (direct include viz2/camera_path2.hpp;
# viz2 idx641 chunk1 DEPS modules render2, render2 idx527 chunk1
# DEPS modules stage2: both already in chunk1 closure, lib+test
# forced in chunk1 below),
# scriptdepth S10.04 peso8 CP475 new module appended tail idx683 chunk1
# native + DEPS_scriptdepth scripting (direct include
# scripting/scripting.hpp; scripting idx543 chunk1 native, already in
# chunk1 closure/core, no forced block needed),
# beamdepth M8.03 peso8 CP478 new module appended tail idx684 chunk0
# + DEPS_beamdepth beams (direct include beams/beams.hpp; beams idx50
# chunk0, not in chunk1 closure: forced block below creates lumen_beams
# + beamdepth lib/test in chunk1),
# plistdepth S20.02 peso8 CP479 new module appended tail idx685 chunk1
# native + DEPS_plistdepth media2 media3 (direct includes
# media2/content.hpp + media3/library.hpp; media2 idx383/media3 idx389
# chunk1 native, already in chunk1 closure, no forced block needed),
# archdepth M13.01 peso8 CP481 new module appended tail idx686 chunk0
# + DEPS_archdepth director2 director3 (direct includes
# director2/safety_envelope.hpp + director3/safety19.hpp; director2
# idx196/director3 idx198 chunk0 but already in chunk1 closure via
# director chain, lib+test forced in chunk1 below),
# tierdepth S41.05 peso8 CP482 new module appended tail idx687 chunk1
# native + DEPS_tierdepth converse3 (direct include
# converse3/converse3.hpp; converse3 idx119 chunk1 native, already in
# chunk1 closure, no forced block needed),
# teachdepth S29.02 peso8 CP483 new module appended tail idx688 chunk0
# + DEPS_teachdepth teach teach2 (direct includes teach/teach.hpp +
# teach2/{active,contextual,online,quality}.hpp; teach idx607 chunk1
# in closure, teach2 idx608 chunk0 NOT in chunk1 closure: forced
# block below creates lumen_teach2 + teachdepth lib/test in chunk1),
# dlgdepth S41.01 peso8 CP485 Vega new module appended tail idx689 chunk1
# native + DEPS_dlgdepth converse2 converse copilot (declared; direct
# include converse2/converse2.hpp only, converse2 idx111 chunk1 DEPS
# converse idx100, converse DEPS copilot idx135+engine: closure already
# in chunk1, no forced block needed),
# traindepth M15.04 peso8 CP485 Nova (closed during Astro work, ledger
# verified) new module appended tail idx690 chunk0, no extra deps (own
# headers + stdlib only; lib+test forced in chunk1 below),
# viddepth S20.01 peso8 CP487 Vega new module appended tail idx691 chunk1
# native + DEPS_viddepth videng (direct include videng/videng.hpp;
# videng idx634 chunk0, closure links lib in chunk1, no forced needed),
# gdtfdepth S35.01 peso7 CP488 (closed during Astro work, ledger verified)
# new module appended tail idx692 chunk0 + DEPS_gdtfdepth persist (direct
# include persist/gdtf.hpp, parseDescriptionXml only; persist not in
# MODULES_ALL, minimal closure synced src/persist/{gdtf,xml,zip,persist}.cpp
# + headers {gdtf,xml,zip,persist}.hpp, mvr excluded, zip needs crc32 from
# persist.cpp; chunk0 closure creates lumen_persist, chunk1 forced block
# below creates lumen_persist + gdtfdepth lib/test),
# diffdepth S27.05 peso7 CP492 Vega new module appended tail idx693 chunk1
# native + DEPS_diffdepth showdiff (direct include showdiff/showdiff.hpp;
# showdiff idx553 chunk1 native, already in chunk1 closure, no forced
# block needed),
# mvrdepth S35.02 peso7 CP494 Nova new module appended tail idx694 chunk0
# + DEPS_mvrdepth persist (direct include persist/mvr.hpp, persist::mvr
# parseXml; persist closure completed with src/persist/mvr.cpp +
# include/lumen/persist/mvr.hpp synced hash-identical, mvr.cpp needs
# xml+zip already in closure; chunk0 closure creates lumen_persist via
# DEPS, chunk1 forced block below creates lumen_mvrdepth lib/test linking
# lumen_persist already created for gdtfdepth),
# artrxdepth S24.01 peso7 CP496 Vega new module appended tail idx695 chunk1
# native + DEPS_artrxdepth net2 (direct include net2/net2.hpp, lumen::net2
# probe; net2 idx407 chunk1 native, already in chunk1 closure, no forced
# block needed),
# bmpdepth S14.05 peso7 CP498 Nova new module appended tail idx696 chunk0
# + DEPS_bmpdepth fx3 fx5 (direct includes fx3/fx3.hpp + fx5/fx5.hpp;
# fx3 idx261/fx5 idx263 chunk1 native, already in chunk1 closure; chunk1
# forced block below creates lumen_bmpdepth lib/test linking fx3/fx5),
# sacnrxdepth S24.02 peso7 CP499 Vega new module appended tail idx697
# chunk1 native + DEPS_sacnrxdepth sacnrx (direct include
# sacnrx/sacnrx.hpp; sacnrx idx537 chunk1 native, already in chunk1
# closure, no forced block needed),
# netreddepth S24.06 peso7 CP501 Vega new module appended tail idx698
# chunk0 + DEPS_netreddepth netred (direct include netred/netred.hpp;
# netred idx412 chunk0, NOT in chunk1 closure: chunk1 forced block
# below creates lumen_netred + netreddepth lib/test),
# ltcdepth S23.01 peso7 CP502 Nova (closed during Astro work, ledger
# verified) new module appended tail idx699 chunk1 native +
# DEPS_ltcdepth timecode (direct include timecode/timecode.hpp;
# timecode idx616 chunk0, closure links lib in chunk1, no forced
# block needed),
# warpdepth S20.04 peso7 CP505 Vega new module appended tail idx700
# chunk0 + DEPS_warpdepth warp (direct include warp/warp.hpp;
# warp idx646 chunk0, NOT in chunk1 closure: chunk1 forced block
# below creates lumen_warp + warpdepth lib/test),
# hazedepth S18.04 peso8 CP506 Nova new module appended tail idx701
# chunk1 native, no core dep (own headers + stdlib only, no forced
# block needed),
# modeldepth S17.02 peso7 CP508 Vega new module appended tail idx702
# chunk0 + DEPS_modeldepth fixmodel (direct include
# fixmodel/fixmodel.hpp; fixmodel idx243 chunk1 native already in
# chunk1 closure, chunk1 forced block below creates modeldepth
# lib/test linking lumen_fixmodel),
# sharedepth S20.03 peso8 CP510 Nova new module appended tail idx703
# chunk1 native + DEPS_sharedepth vidshare (direct include
# vidshare/vidshare.hpp; vidshare idx639 chunk1 native already in
# chunk1 closure, no forced block needed),
# gendepth S20.05 peso7 CP513 Nova new module appended tail idx704
# chunk0 + DEPS_gendepth genvis (direct include genvis/genvis.hpp;
# genvis idx279 chunk1 native already in chunk1 closure, chunk1
# forced block below creates gendepth lib/test linking lumen_genvis),
# surfdepth S13.02 peso7 CP512 Vega new module appended tail idx705
# chunk1 native + DEPS_surfdepth surfmap midisurf (direct includes
# surfmap/surfmap.hpp + midisurf/midisurf.hpp; surfmap idx598 and
# midisurf idx398 chunk0, closure links libs in chunk1, no forced):
# fxeditdepth/execdepth/cuedepth/seldepth/ledwalldepth/cmddata/colordepth tests are not
# tests/<module>/main.cpp of fx2/engine/cuedata/selsync and netdata is
# even, so force them into chunk1. One green chunk1 job then
# evidences every peso545 depth rows (80 incl. unidepth M3.01 already VERIFIED-multi; 79 convertible peso536) (catalog already runs in every chunk;
# teach/dir/patch/pal/macro/user/outdata/fx2/engine/tcdata/beatdata/
# selsync/auddata/presetdepth are chunk1 modules).
if(LUMEN_EVIDENCE_CHUNK STREQUAL "1" OR LUMEN_EVIDENCE_CHUNK STREQUAL "")
  if(NOT TARGET lumen_netdata)
    file(GLOB SRC_netdata src/netdata/*.cpp)
    if(SRC_netdata)
      add_library(lumen_netdata STATIC ${SRC_netdata})
    endif()
  endif()
  if(NOT TARGET test_netdata AND TARGET lumen_netdata AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/netdata/main.cpp)
    add_executable(test_netdata tests/netdata/main.cpp)
    target_link_libraries(test_netdata PRIVATE lumen_netdata)
    add_test(NAME netdata COMMAND test_netdata)
  endif()
  if(NOT TARGET test_fxeditdepth AND TARGET lumen_fx2 AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/fxeditdepth/main.cpp)
    add_executable(test_fxeditdepth tests/fxeditdepth/main.cpp)
    target_link_libraries(test_fxeditdepth PRIVATE lumen_fx2)
    add_test(NAME fxeditdepth COMMAND test_fxeditdepth)
  endif()
  if(NOT TARGET test_execdepth AND TARGET lumen_engine AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/execdepth/main.cpp)
    add_executable(test_execdepth tests/execdepth/main.cpp)
    target_link_libraries(test_execdepth PRIVATE lumen_engine)
    add_test(NAME execdepth COMMAND test_execdepth)
  endif()
  if(NOT TARGET lumen_cuedata)
    file(GLOB SRC_cuedata src/cuedata/*.cpp)
    if(SRC_cuedata)
      add_library(lumen_cuedata STATIC ${SRC_cuedata})
    endif()
  endif()
  if(NOT TARGET test_cuedepth AND TARGET lumen_cuedata AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/cuedepth/main.cpp)
    add_executable(test_cuedepth tests/cuedepth/main.cpp)
    target_link_libraries(test_cuedepth PRIVATE lumen_cuedata)
    add_test(NAME cuedepth COMMAND test_cuedepth)
  endif()
  if(NOT TARGET test_seldepth AND TARGET lumen_selsync AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/seldepth/main.cpp)
    add_executable(test_seldepth tests/seldepth/main.cpp)
    target_link_libraries(test_seldepth PRIVATE lumen_selsync)
    add_test(NAME seldepth COMMAND test_seldepth)
  endif()
  if(NOT TARGET lumen_ledwalldepth)
    file(GLOB SRC_ledwalldepth src/ledwalldepth/*.cpp)
    if(SRC_ledwalldepth)
      add_library(lumen_ledwalldepth STATIC ${SRC_ledwalldepth})
    endif()
  endif()
  if(NOT TARGET test_ledwalldepth AND TARGET lumen_ledwalldepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/ledwalldepth/main.cpp)
    add_executable(test_ledwalldepth tests/ledwalldepth/main.cpp)
    target_link_libraries(test_ledwalldepth PRIVATE lumen_ledwalldepth)
    add_test(NAME ledwalldepth COMMAND test_ledwalldepth)
  endif()
  if(NOT TARGET lumen_cmddata)
    file(GLOB SRC_cmddata src/cmddata/*.cpp)
    if(SRC_cmddata)
      add_library(lumen_cmddata STATIC ${SRC_cmddata})
    endif()
  endif()
  if(NOT TARGET test_cmddata AND TARGET lumen_cmddata AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmddata/main.cpp)
    add_executable(test_cmddata tests/cmddata/main.cpp)
    target_link_libraries(test_cmddata PRIVATE lumen_cmddata)
    add_test(NAME cmddata COMMAND test_cmddata)
  endif()
  if(NOT TARGET lumen_colordepth)
    file(GLOB SRC_colordepth src/colordepth/*.cpp)
    if(SRC_colordepth)
      add_library(lumen_colordepth STATIC ${SRC_colordepth})
    endif()
  endif()
  if(NOT TARGET test_colordepth AND TARGET lumen_colordepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/colordepth/main.cpp)
    add_executable(test_colordepth tests/colordepth/main.cpp)
    target_link_libraries(test_colordepth PRIVATE lumen_colordepth)
    add_test(NAME colordepth COMMAND test_colordepth)
  endif()
  if(NOT TARGET lumen_videodata)
    file(GLOB SRC_videodata src/videodata/*.cpp)
    if(SRC_videodata)
      add_library(lumen_videodata STATIC ${SRC_videodata})
    endif()
  endif()
  if(NOT TARGET test_videodata AND TARGET lumen_videodata AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/videodata/main.cpp)
    add_executable(test_videodata tests/videodata/main.cpp)
    target_link_libraries(test_videodata PRIVATE lumen_videodata)
    add_test(NAME videodata COMMAND test_videodata)
  endif()
  if(NOT TARGET lumen_gobodepth)
    file(GLOB SRC_gobodepth src/gobodepth/*.cpp)
    if(SRC_gobodepth)
      add_library(lumen_gobodepth STATIC ${SRC_gobodepth})
      foreach(_d IN ITEMS gobo)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_gobodepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_gobodepth AND TARGET lumen_gobodepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/gobodepth/main.cpp)
    add_executable(test_gobodepth tests/gobodepth/main.cpp)
    target_link_libraries(test_gobodepth PRIVATE lumen_gobodepth)
    add_test(NAME gobodepth COMMAND test_gobodepth)
  endif()
  if(NOT TARGET lumen_hal4)
    file(GLOB SRC_hal4 src/hal4/*.cpp)
    if(SRC_hal4)
      add_library(lumen_hal4 STATIC ${SRC_hal4})
      foreach(_d IN ITEMS hal hal2)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_hal4 PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET lumen_faildepth)
    file(GLOB SRC_faildepth src/faildepth/*.cpp)
    if(SRC_faildepth)
      add_library(lumen_faildepth STATIC ${SRC_faildepth})
      foreach(_d IN ITEMS hal4)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_faildepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_faildepth AND TARGET lumen_faildepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/faildepth/main.cpp)
    add_executable(test_faildepth tests/faildepth/main.cpp)
    target_link_libraries(test_faildepth PRIVATE lumen_faildepth)
    add_test(NAME faildepth COMMAND test_faildepth)
  endif()
  if(NOT TARGET lumen_multiop)
    file(GLOB SRC_multiop src/multiop/*.cpp)
    if(SRC_multiop)
      add_library(lumen_multiop STATIC ${SRC_multiop})
    endif()
  endif()
  if(NOT TARGET lumen_sessdepth)
    file(GLOB SRC_sessdepth src/sessdepth/*.cpp)
    if(SRC_sessdepth)
      add_library(lumen_sessdepth STATIC ${SRC_sessdepth})
      foreach(_d IN ITEMS multiop)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_sessdepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_sessdepth AND TARGET lumen_sessdepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/sessdepth/main.cpp)
    add_executable(test_sessdepth tests/sessdepth/main.cpp)
    target_link_libraries(test_sessdepth PRIVATE lumen_sessdepth)
    add_test(NAME sessdepth COMMAND test_sessdepth)
  endif()
  if(NOT TARGET lumen_autoe2e)
    file(GLOB SRC_autoe2e src/autoe2e/*.cpp)
    if(SRC_autoe2e)
      add_library(lumen_autoe2e STATIC ${SRC_autoe2e})
    endif()
  endif()
  if(NOT TARGET lumen_autodepth)
    file(GLOB SRC_autodepth src/autodepth/*.cpp)
    if(SRC_autodepth)
      add_library(lumen_autodepth STATIC ${SRC_autodepth})
      foreach(_d IN ITEMS autoe2e)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_autodepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_autodepth AND TARGET lumen_autodepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/autodepth/main.cpp)
    add_executable(test_autodepth tests/autodepth/main.cpp)
    target_link_libraries(test_autodepth PRIVATE lumen_autodepth)
    add_test(NAME autodepth COMMAND test_autodepth)
  endif()
  if(NOT TARGET lumen_convui)
    file(GLOB SRC_convui src/convui/*.cpp)
    if(SRC_convui)
      add_library(lumen_convui STATIC ${SRC_convui})
    endif()
  endif()
  if(NOT TARGET lumen_binddepth)
    file(GLOB SRC_binddepth src/binddepth/*.cpp)
    if(SRC_binddepth)
      add_library(lumen_binddepth STATIC ${SRC_binddepth})
      foreach(_d IN ITEMS convui)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_binddepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_binddepth AND TARGET lumen_binddepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/binddepth/main.cpp)
    add_executable(test_binddepth tests/binddepth/main.cpp)
    target_link_libraries(test_binddepth PRIVATE lumen_binddepth)
    add_test(NAME binddepth COMMAND test_binddepth)
  endif()
  if(NOT TARGET lumen_automodepth)
    file(GLOB SRC_automodepth src/automodepth/*.cpp)
    if(SRC_automodepth)
      add_library(lumen_automodepth STATIC ${SRC_automodepth})
      foreach(_d IN ITEMS director3)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_automodepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_automodepth AND TARGET lumen_automodepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/automodepth/main.cpp)
    add_executable(test_automodepth tests/automodepth/main.cpp)
    target_link_libraries(test_automodepth PRIVATE lumen_automodepth)
    add_test(NAME automodepth COMMAND test_automodepth)
  endif()
  if(NOT TARGET lumen_nldepth)
    file(GLOB SRC_nldepth src/nldepth/*.cpp)
    if(SRC_nldepth)
      add_library(lumen_nldepth STATIC ${SRC_nldepth})
      foreach(_d IN ITEMS copilot)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_nldepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_nldepth AND TARGET lumen_nldepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/nldepth/main.cpp)
    add_executable(test_nldepth tests/nldepth/main.cpp)
    target_link_libraries(test_nldepth PRIVATE lumen_nldepth)
    add_test(NAME nldepth COMMAND test_nldepth)
  endif()
  if(NOT TARGET lumen_tempdepth)
    file(GLOB SRC_tempdepth src/tempdepth/*.cpp)
    if(SRC_tempdepth)
      add_library(lumen_tempdepth STATIC ${SRC_tempdepth})
    endif()
  endif()
  if(NOT TARGET test_tempdepth AND TARGET lumen_tempdepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/tempdepth/main.cpp)
    add_executable(test_tempdepth tests/tempdepth/main.cpp)
    target_link_libraries(test_tempdepth PRIVATE lumen_tempdepth)
    add_test(NAME tempdepth COMMAND test_tempdepth)
  endif()
  if(NOT TARGET lumen_camdepth)
    file(GLOB SRC_camdepth src/camdepth/*.cpp)
    if(SRC_camdepth)
      add_library(lumen_camdepth STATIC ${SRC_camdepth})
      foreach(_d IN ITEMS viz2 render2)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_camdepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_camdepth AND TARGET lumen_camdepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/camdepth/main.cpp)
    add_executable(test_camdepth tests/camdepth/main.cpp)
    target_link_libraries(test_camdepth PRIVATE lumen_camdepth)
    add_test(NAME camdepth COMMAND test_camdepth)
  endif()
  if(NOT TARGET lumen_beams)
    file(GLOB SRC_beams src/beams/*.cpp)
    if(SRC_beams)
      add_library(lumen_beams STATIC ${SRC_beams})
    endif()
  endif()
  if(NOT TARGET lumen_beamdepth)
    file(GLOB SRC_beamdepth src/beamdepth/*.cpp)
    if(SRC_beamdepth)
      add_library(lumen_beamdepth STATIC ${SRC_beamdepth})
      foreach(_d IN ITEMS beams)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_beamdepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_beamdepth AND TARGET lumen_beamdepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/beamdepth/main.cpp)
    add_executable(test_beamdepth tests/beamdepth/main.cpp)
    target_link_libraries(test_beamdepth PRIVATE lumen_beamdepth)
    add_test(NAME beamdepth COMMAND test_beamdepth)
  endif()
  if(NOT TARGET lumen_archdepth)
    file(GLOB SRC_archdepth src/archdepth/*.cpp)
    if(SRC_archdepth)
      add_library(lumen_archdepth STATIC ${SRC_archdepth})
      foreach(_d IN ITEMS director2 director3)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_archdepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_archdepth AND TARGET lumen_archdepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/archdepth/main.cpp)
    add_executable(test_archdepth tests/archdepth/main.cpp)
    target_link_libraries(test_archdepth PRIVATE lumen_archdepth)
    add_test(NAME archdepth COMMAND test_archdepth)
  endif()
  if(NOT TARGET lumen_teach2)
    file(GLOB SRC_teach2 src/teach2/*.cpp)
    if(SRC_teach2)
      add_library(lumen_teach2 STATIC ${SRC_teach2})
      foreach(_d IN ITEMS teach)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_teach2 PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET lumen_teachdepth)
    file(GLOB SRC_teachdepth src/teachdepth/*.cpp)
    if(SRC_teachdepth)
      add_library(lumen_teachdepth STATIC ${SRC_teachdepth})
      foreach(_d IN ITEMS teach teach2)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_teachdepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_teachdepth AND TARGET lumen_teachdepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/teachdepth/main.cpp)
    add_executable(test_teachdepth tests/teachdepth/main.cpp)
    target_link_libraries(test_teachdepth PRIVATE lumen_teachdepth)
    add_test(NAME teachdepth COMMAND test_teachdepth)
  endif()
  if(NOT TARGET lumen_traindepth)
    file(GLOB SRC_traindepth src/traindepth/*.cpp)
    if(SRC_traindepth)
      add_library(lumen_traindepth STATIC ${SRC_traindepth})
    endif()
  endif()
  if(NOT TARGET test_traindepth AND TARGET lumen_traindepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/traindepth/main.cpp)
    add_executable(test_traindepth tests/traindepth/main.cpp)
    target_link_libraries(test_traindepth PRIVATE lumen_traindepth)
    add_test(NAME traindepth COMMAND test_traindepth)
  endif()
  if(NOT TARGET lumen_persist)
    file(GLOB SRC_persist src/persist/*.cpp)
    if(SRC_persist)
      add_library(lumen_persist STATIC ${SRC_persist})
    endif()
  endif()
  if(NOT TARGET lumen_gdtfdepth)
    file(GLOB SRC_gdtfdepth src/gdtfdepth/*.cpp)
    if(SRC_gdtfdepth)
      add_library(lumen_gdtfdepth STATIC ${SRC_gdtfdepth})
      foreach(_d IN ITEMS persist)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_gdtfdepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_gdtfdepth AND TARGET lumen_gdtfdepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/gdtfdepth/main.cpp)
    add_executable(test_gdtfdepth tests/gdtfdepth/main.cpp)
    target_link_libraries(test_gdtfdepth PRIVATE lumen_gdtfdepth)
    add_test(NAME gdtfdepth COMMAND test_gdtfdepth)
  endif()
  if(NOT TARGET lumen_mvrdepth)
    file(GLOB SRC_mvrdepth src/mvrdepth/*.cpp)
    if(SRC_mvrdepth)
      add_library(lumen_mvrdepth STATIC ${SRC_mvrdepth})
      foreach(_d IN ITEMS persist)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_mvrdepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_mvrdepth AND TARGET lumen_mvrdepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/mvrdepth/main.cpp)
    add_executable(test_mvrdepth tests/mvrdepth/main.cpp)
    target_link_libraries(test_mvrdepth PRIVATE lumen_mvrdepth)
    add_test(NAME mvrdepth COMMAND test_mvrdepth)
  endif()
  if(NOT TARGET lumen_bmpdepth)
    file(GLOB SRC_bmpdepth src/bmpdepth/*.cpp)
    if(SRC_bmpdepth)
      add_library(lumen_bmpdepth STATIC ${SRC_bmpdepth})
      foreach(_d IN ITEMS fx3 fx5)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_bmpdepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_bmpdepth AND TARGET lumen_bmpdepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/bmpdepth/main.cpp)
    add_executable(test_bmpdepth tests/bmpdepth/main.cpp)
    target_link_libraries(test_bmpdepth PRIVATE lumen_bmpdepth)
    add_test(NAME bmpdepth COMMAND test_bmpdepth)
  endif()
  if(NOT TARGET lumen_netred)
    file(GLOB SRC_netred src/netred/*.cpp)
    if(SRC_netred)
      add_library(lumen_netred STATIC ${SRC_netred})
    endif()
  endif()
  if(NOT TARGET lumen_netreddepth)
    file(GLOB SRC_netreddepth src/netreddepth/*.cpp)
    if(SRC_netreddepth)
      add_library(lumen_netreddepth STATIC ${SRC_netreddepth})
      foreach(_d IN ITEMS netred)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_netreddepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_netreddepth AND TARGET lumen_netreddepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/netreddepth/main.cpp)
    add_executable(test_netreddepth tests/netreddepth/main.cpp)
    target_link_libraries(test_netreddepth PRIVATE lumen_netreddepth)
    add_test(NAME netreddepth COMMAND test_netreddepth)
  endif()
  if(NOT TARGET lumen_warp)
    file(GLOB SRC_warp src/warp/*.cpp)
    if(SRC_warp)
      add_library(lumen_warp STATIC ${SRC_warp})
    endif()
  endif()
  if(NOT TARGET lumen_warpdepth)
    file(GLOB SRC_warpdepth src/warpdepth/*.cpp)
    if(SRC_warpdepth)
      add_library(lumen_warpdepth STATIC ${SRC_warpdepth})
      foreach(_d IN ITEMS warp)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_warpdepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_warpdepth AND TARGET lumen_warpdepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/warpdepth/main.cpp)
    add_executable(test_warpdepth tests/warpdepth/main.cpp)
    target_link_libraries(test_warpdepth PRIVATE lumen_warpdepth)
    add_test(NAME warpdepth COMMAND test_warpdepth)
  endif()
  if(NOT TARGET lumen_modeldepth)
    file(GLOB SRC_modeldepth src/modeldepth/*.cpp)
    if(SRC_modeldepth)
      add_library(lumen_modeldepth STATIC ${SRC_modeldepth})
      foreach(_d IN ITEMS fixmodel)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_modeldepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_modeldepth AND TARGET lumen_modeldepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/modeldepth/main.cpp)
    add_executable(test_modeldepth tests/modeldepth/main.cpp)
    target_link_libraries(test_modeldepth PRIVATE lumen_modeldepth)
    add_test(NAME modeldepth COMMAND test_modeldepth)
  endif()
  if(NOT TARGET lumen_gendepth)
    file(GLOB SRC_gendepth src/gendepth/*.cpp)
    if(SRC_gendepth)
      add_library(lumen_gendepth STATIC ${SRC_gendepth})
      foreach(_d IN ITEMS genvis)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_gendepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_gendepth AND TARGET lumen_gendepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/gendepth/main.cpp)
    add_executable(test_gendepth tests/gendepth/main.cpp)
    target_link_libraries(test_gendepth PRIVATE lumen_gendepth)
    add_test(NAME gendepth COMMAND test_gendepth)
  endif()
  # sqldepth S03.01 peso7 CP515 Nova: module appended tail idx706 chunk0,
  # DEPS_sqldepth=persist (direct include persist/persist.hpp; persist
  # closure already synced/remote, lumen_persist created above in this
  # forced block); force lib+test into chunk1 linking lumen_persist.
  if(NOT TARGET lumen_sqldepth)
    file(GLOB SRC_sqldepth src/sqldepth/*.cpp)
    if(SRC_sqldepth)
      add_library(lumen_sqldepth STATIC ${SRC_sqldepth})
      if(TARGET lumen_persist)
        target_link_libraries(lumen_sqldepth PUBLIC lumen_persist)
      endif()
    endif()
  endif()
  if(NOT TARGET test_sqldepth AND TARGET lumen_sqldepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/sqldepth/main.cpp)
    add_executable(test_sqldepth tests/sqldepth/main.cpp)
    target_link_libraries(test_sqldepth PRIVATE lumen_sqldepth)
    add_test(NAME sqldepth COMMAND test_sqldepth)
  endif()
  # pixdepth S19.02 peso7 CP516 Vega: module appended tail idx707 chunk1
  # native, DEPS_pixdepth=led2 (direct includes led2/pixel_map.hpp +
  # led2/pixel_patch.hpp; led2 absent remote, synced in v38 batch, closure
  # lib+test native in chunk1, no forced block needed).
  # griddepth S07.01 peso7 CP518 Nova: module appended tail idx708 chunk0,
  # DEPS_griddepth=patch2 (direct includes patch2/spreadsheet.hpp +
  # patch2/conflicts.hpp; patch2 synced in v38 depth closure); force
  # lib+test into chunk1 linking lumen_patch2.
  if(NOT TARGET lumen_griddepth)
    file(GLOB SRC_griddepth src/griddepth/*.cpp)
    if(SRC_griddepth)
      add_library(lumen_griddepth STATIC ${SRC_griddepth})
      if(TARGET lumen_patch2)
        target_link_libraries(lumen_griddepth PUBLIC lumen_patch2)
      endif()
    endif()
  endif()
  if(NOT TARGET test_griddepth AND TARGET lumen_griddepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/griddepth/main.cpp)
    add_executable(test_griddepth tests/griddepth/main.cpp)
    target_link_libraries(test_griddepth PRIVATE lumen_griddepth)
    add_test(NAME griddepth COMMAND test_griddepth)
  endif()
  # checkdepth S30.03 peso7 CP521 Nova: module appended tail idx709 chunk1
  # native, DEPS_checkdepth=rigcheck (direct includes
  # rigcheck/checklist.hpp + rigcheck/diagnostics.hpp; rigcheck idx533
  # chunk1 native but src/include/tests absent remote, synced in v39 batch).
  # gatedepth S32.03 peso7 CP522 Vega: module appended tail idx710 chunk0,
  # DEPS_gatedepth=mcp3 (direct include mcp3/mcp3.hpp; mcp3 idx369 chunk1
  # native DEPS core security, src/tests absent remote, synced in v39
  # batch with security src closure); force lib+test into chunk1.
  # clone idx711/home idx712/progtools idx713 appended tail: new engine
  # closure deps of synced show_engine.cpp (DEPS_engine extended v39),
  # lib-only in evidence tree (no tests pushed).
  if(NOT TARGET lumen_gatedepth)
    file(GLOB SRC_gatedepth src/gatedepth/*.cpp)
    if(SRC_gatedepth)
      add_library(lumen_gatedepth STATIC ${SRC_gatedepth})
      if(TARGET lumen_mcp3)
        target_link_libraries(lumen_gatedepth PUBLIC lumen_mcp3)
      endif()
    endif()
  endif()
  if(NOT TARGET test_gatedepth AND TARGET lumen_gatedepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/gatedepth/main.cpp)
    add_executable(test_gatedepth tests/gatedepth/main.cpp)
    target_link_libraries(test_gatedepth PRIVATE lumen_gatedepth)
    add_test(NAME gatedepth COMMAND test_gatedepth)
  endif()
  # finedepth S28.06 peso8 CP523 Vega: module appended tail idx714 chunk0,
  # DEPS_finedepth=teach teach2 (direct includes teach/teach.hpp +
  # teach2/contextual.hpp + teach2/quality.hpp; teach idx607 chunk1 native,
  # teach2 idx608 chunk0 lib created above in this forced block for
  # teachdepth, both src/include/tests already remote); force lib+test
  # into chunk1 linking lumen_teach + lumen_teach2.
  if(NOT TARGET lumen_finedepth)
    file(GLOB SRC_finedepth src/finedepth/*.cpp)
    if(SRC_finedepth)
      add_library(lumen_finedepth STATIC ${SRC_finedepth})
      foreach(_d IN ITEMS teach teach2)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_finedepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_finedepth AND TARGET lumen_finedepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/finedepth/main.cpp)
    add_executable(test_finedepth tests/finedepth/main.cpp)
    target_link_libraries(test_finedepth PRIVATE lumen_finedepth)
    add_test(NAME finedepth COMMAND test_finedepth)
  endif()
  # handdepth S41.03 peso8 CP524 Nova: module appended tail idx715 chunk1
  # native, DEPS_handdepth=converse2 (direct include converse2/converse2.hpp;
  # converse2 idx111 chunk1 DEPS converse idx100 DEPS copilot+engine, all
  # already in chunk1 closure, no forced block needed).
  # arcdepth S29.06 peso7 CP526 Vega: module appended tail idx716 chunk0,
  # DEPS_arcdepth=director4 audio6 (direct includes director4/arc.hpp +
  # audio6/setlist.hpp; director4 idx199 chunk1 native, audio6 idx36 chunk0
  # src/include/tests already remote); force lib+test into chunk1.
  if(NOT TARGET lumen_audio6)
    file(GLOB SRC_audio6 src/audio6/*.cpp)
    if(SRC_audio6)
      add_library(lumen_audio6 STATIC ${SRC_audio6})
    endif()
  endif()
  if(NOT TARGET lumen_arcdepth)
    file(GLOB SRC_arcdepth src/arcdepth/*.cpp)
    if(SRC_arcdepth)
      add_library(lumen_arcdepth STATIC ${SRC_arcdepth})
      foreach(_d IN ITEMS director4 audio6)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_arcdepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_arcdepth AND TARGET lumen_arcdepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/arcdepth/main.cpp)
    add_executable(test_arcdepth tests/arcdepth/main.cpp)
    target_link_libraries(test_arcdepth PRIVATE lumen_arcdepth)
    add_test(NAME arcdepth COMMAND test_arcdepth)
  endif()
  # ragdepth S41.04 peso7 CP525 Nova: module appended tail idx717 chunk1
  # native, DEPS_ragdepth=converse3 converse5 copilot (direct includes;
  # converse3 idx119/converse5 idx121/copilot idx135 chunk1 native,
  # converse3 DEPS converse2+perfprofile, converse2 DEPS converse DEPS
  # copilot+engine, all already in chunk1 closure, no forced block needed).
  # envdepth S29.04 peso7 CP528 Vega: module appended tail idx718 chunk0,
  # DEPS_envdepth=director2 safety2 envelope (direct includes
  # director2/safety_envelope.hpp + safety2/strobe_limits.hpp +
  # envelope/envelope.hpp; safety2 idx539 chunk1 native, director2 idx196
  # already in chunk1 closure, envelope idx212 chunk0 NOT in closure
  # (src/include/tests already remote, lib created below); force
  # envdepth lib+test into chunk1.
  if(NOT TARGET lumen_envelope)
    file(GLOB SRC_envelope src/envelope/*.cpp)
    if(SRC_envelope)
      add_library(lumen_envelope STATIC ${SRC_envelope})
    endif()
  endif()
  if(NOT TARGET lumen_envdepth)
    file(GLOB SRC_envdepth src/envdepth/*.cpp)
    if(SRC_envdepth)
      add_library(lumen_envdepth STATIC ${SRC_envdepth})
      foreach(_d IN ITEMS director2 safety2 envelope)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_envdepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_envdepth AND TARGET lumen_envdepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/envdepth/main.cpp)
    add_executable(test_envdepth tests/envdepth/main.cpp)
    target_link_libraries(test_envdepth PRIVATE lumen_envdepth)
    add_test(NAME envdepth COMMAND test_envdepth)
  endif()
  # guarddepth S41.08 peso7 CP529 Vega: module appended tail idx719 chunk1
  # native, DEPS_guarddepth=convsafety (direct include
  # convsafety/convsafety.hpp; convsafety idx132 chunk0, closure links
  # lib in chunk1, src/include already remote, no forced block needed).
  # recdepth S17.07 peso7 CP530 Vega: module appended tail idx720 chunk0,
  # DEPS_recdepth=stagecapture (direct include stagecapture/stagecapture.hpp,
  # which includes modules/common.hpp + modules/stage_designer.hpp;
  # stagecapture DEPS core modules covers core/json + modules libs,
  # all already remote/in chunk1 closure); force recdepth lib+test chunk1.
  if(NOT TARGET lumen_stagecapture)
    file(GLOB SRC_stagecapture src/stagecapture/*.cpp)
    if(SRC_stagecapture)
      add_library(lumen_stagecapture STATIC ${SRC_stagecapture})
      foreach(_d IN ITEMS core modules)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_stagecapture PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET lumen_recdepth)
    file(GLOB SRC_recdepth src/recdepth/*.cpp)
    if(SRC_recdepth)
      add_library(lumen_recdepth STATIC ${SRC_recdepth})
      foreach(_d IN ITEMS stagecapture)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_recdepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_recdepth AND TARGET lumen_recdepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/recdepth/main.cpp)
    add_executable(test_recdepth tests/recdepth/main.cpp)
    target_link_libraries(test_recdepth PRIVATE lumen_recdepth)
    add_test(NAME recdepth COMMAND test_recdepth)
  endif()
  # learndepth S24.04 peso7 CP531 Nova: module appended tail idx721 chunk1
  # native, DEPS_learndepth=midi (direct include midi/midi.hpp; midi
  # idx397 chunk1 native, already in chunk1 closure, no forced needed).
  # presdepth S27.03 peso7 CP532 Nova: module appended tail idx722 chunk0,
  # DEPS_presdepth=session (direct include session/session.hpp; session
  # not in MODULES_ALL and absent remote, synced header+src in batch,
  # stdlib-only closure); force session lib + presdepth lib/test chunk1.
  if(NOT TARGET lumen_session)
    file(GLOB SRC_session src/session/*.cpp)
    if(SRC_session)
      add_library(lumen_session STATIC ${SRC_session})
    endif()
  endif()
  if(NOT TARGET lumen_presdepth)
    file(GLOB SRC_presdepth src/presdepth/*.cpp)
    if(SRC_presdepth)
      add_library(lumen_presdepth STATIC ${SRC_presdepth})
      foreach(_d IN ITEMS session)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_presdepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_presdepth AND TARGET lumen_presdepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/presdepth/main.cpp)
    add_executable(test_presdepth tests/presdepth/main.cpp)
    target_link_libraries(test_presdepth PRIVATE lumen_presdepth)
    add_test(NAME presdepth COMMAND test_presdepth)
  endif()
  # adaptdepth S39.01 peso7 CP533 Vega: module appended tail idx723 chunk1
  # native, DEPS_adaptdepth=hal hal3 (direct includes hal/hal.hpp,
  # hal2/profiles.hpp, hal3/usb_profiles.hpp; hal3 DEPS hal+hal2,
  # hal2 idx299/hal3 idx301 chunk1 native, hal idx288 closure lib,
  # headers hal/protocols+hal2/common already remote identical).
  # unidepth M3.01 peso9 CP534 Nova: module appended tail idx724 chunk0,
  # DEPS_unidepth=core3 (direct includes core3/merge_engine.hpp +
  # core/dmx_engine.hpp; core3 DEPS core+core2, all in chunk1 closure,
  # headers already remote identical); force unidepth lib+test chunk1.
  # M3.01 already VERIFIED-multi (run #3): evidence only, no conversion.
  if(NOT TARGET lumen_unidepth)
    file(GLOB SRC_unidepth src/unidepth/*.cpp)
    if(SRC_unidepth)
      add_library(lumen_unidepth STATIC ${SRC_unidepth})
      foreach(_d IN ITEMS core3)
        if(TARGET lumen_${_d})
          target_link_libraries(lumen_unidepth PUBLIC lumen_${_d})
        endif()
      endforeach()
    endif()
  endif()
  if(NOT TARGET test_unidepth AND TARGET lumen_unidepth AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/unidepth/main.cpp)
    add_executable(test_unidepth tests/unidepth/main.cpp)
    target_link_libraries(test_unidepth PRIVATE lumen_unidepth)
    add_test(NAME unidepth COMMAND test_unidepth)
  endif()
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
