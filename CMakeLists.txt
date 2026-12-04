cmake_minimum_required(VERSION 3.25)
project(AllianceX360 VERSION 0.3.0 LANGUAGES CXX)

if(WIN32)
  add_executable(AllianceX360 WIN32 src/main.cpp)
  target_compile_definitions(AllianceX360 PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(AllianceX360 PRIVATE comdlg32 crypt32 shell32 ole32)

  # Independent native shell. Does not spawn or depend on xenia.exe.
  add_executable(AllianceDashboard WIN32 src/standalone_dashboard.cpp)
  target_compile_definitions(AllianceDashboard PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(AllianceDashboard PRIVATE comdlg32 shell32)
else()
  add_executable(AllianceX360 src/main.cpp)
endif()

target_compile_features(AllianceX360 PRIVATE cxx_std_20)
if(TARGET AllianceDashboard)
  target_compile_features(AllianceDashboard PRIVATE cxx_std_20)
endif()
