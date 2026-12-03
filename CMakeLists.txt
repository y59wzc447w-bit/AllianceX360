cmake_minimum_required(VERSION 3.25)
project(AllianceX360 VERSION 0.1.0 LANGUAGES CXX)

add_executable(AllianceX360 src/main.cpp)
target_compile_features(AllianceX360 PRIVATE cxx_std_20)
if(WIN32)
  target_compile_definitions(AllianceX360 PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
endif()
