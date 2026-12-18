cmake_minimum_required(VERSION 3.20)
project(lumen_windows_evidence CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
  add_compile_options(/utf-8 /permissive- /EHsc /W3 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_CRT_SECURE_NO_WARNINGS /D_SCL_SECURE_NO_WARNINGS)
endif()
include_directories(include)
enable_testing()

# Foundation modules covering the 32 VERIFIED-linux ledger rows
# (core, catalog/fixtures, cmd2, fx2, audio, core3, ai) plus gate modules.
set(MODULES core core2 core3 cmd2 fx2 audio ai fixtures
            provgate convplan depthclose runharvest ccfeat adaptmap
            talkplan showready cueguard safegate depthgate instgate)
foreach(m IN LISTS MODULES)
  file(GLOB SRC_${m} src/${m}/*.cpp)
  list(APPEND ALL_SRC ${SRC_${m}})
endforeach()
file(GLOB MODULES_SRC src/modules/*.cpp)
add_library(lumen_evidence_core STATIC ${ALL_SRC} ${MODULES_SRC})

foreach(m IN LISTS MODULES)
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/${m}/main.cpp)
    add_executable(test_${m} tests/${m}/main.cpp)
    target_link_libraries(test_${m} PRIVATE lumen_evidence_core)
    add_test(NAME ${m} COMMAND test_${m})
  endif()
endforeach()
add_executable(test_catalog tests/catalog/main.cpp)
target_link_libraries(test_catalog PRIVATE lumen_evidence_core)
add_test(NAME catalog COMMAND test_catalog)
set_tests_properties(ai fixtures catalog PROPERTIES WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
