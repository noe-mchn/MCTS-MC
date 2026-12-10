cmake_minimum_required(VERSION 3.20)
project(QuoridorAI LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(mlp STATIC
    src/mlp/NeuralNetwork.cpp
    src/mlp/NeuralNetwork.h)
target_include_directories(mlp PUBLIC src/mlp)
add_library(quoridor STATIC
    src/game/GameState.cpp
    src/game/GameState.h
    src/mcts/MCTS.cpp
    src/mcts/MCTS.h
    src/protocol/Protocol.cpp
    src/protocol/Protocol.h)
target_include_directories(quoridor PUBLIC src)
add_library(value_model STATIC src/mlp/ValueModel.cpp src/mlp/ValueModel.h)
target_link_libraries(value_model PUBLIC quoridor mlp)
add_executable(MonIA src/main.cpp)
target_link_libraries(MonIA PRIVATE value_model)
add_executable(TrainValue src/mlp/TrainValue.cpp src/mlp/ValueDataset.cpp src/mlp/SelfPlayDataset.cpp src/mlp/ValueDataset.h)
target_link_libraries(TrainValue PRIVATE value_model)
add_executable(Arena src/Arena.cpp)
target_link_libraries(Arena PRIVATE value_model)
option(BUILD_TESTING "Compiler les tests" ON)
if(MSVC)
    target_compile_options(mlp PRIVATE /W4 /utf-8)
    target_compile_options(quoridor PRIVATE /W4 /utf-8)
    target_compile_options(MonIA PRIVATE /W4 /utf-8)
    target_compile_options(value_model PRIVATE /W4 /utf-8)
    target_compile_options(TrainValue PRIVATE /W4 /utf-8)
    target_compile_options(Arena PRIVATE /W4 /utf-8)
endif()
