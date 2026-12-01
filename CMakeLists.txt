cmake_minimum_required(VERSION 3.20)
project(QuoridorAI LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

##add_library(mlp STATIC src/mlp/NeuralNetwork.cpp)
##target_include_directories(mlp PUBLIC src/mlp)
##add_executable(Neuronne
##    examples/garden/Neuronne.cpp
##    examples/garden/Application.cpp
##    examples/garden/Garden.cpp
##    examples/garden/GardenApp.cpp)
##target_link_libraries(Neuronne PRIVATE mlp)

##if(MSVC)
##    target_compile_options(mlp PRIVATE /W4 /utf-8)
##    target_compile_options(Neuronne PRIVATE /W4 /utf-8)
##endif()

add_executable(QuoridorAI
    src/Protocol.cpp

)