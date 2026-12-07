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
add_executable(MonIA src/main.cpp)
target_link_libraries(MonIA PRIVATE quoridor)
option(BUILD_TESTING "Compiler les tests" ON)
if(BUILD_TESTING)
    enable_testing()
    add_executable(quoridor_tests tests/Tests.cpp)
    target_link_libraries(quoridor_tests PRIVATE quoridor)
    add_test(NAME quoridor_rules_search_protocol COMMAND quoridor_tests)
endif()
if(MSVC)
    target_compile_options(mlp PRIVATE /W4 /utf-8)
    target_compile_options(quoridor PRIVATE /W4 /utf-8)
    target_compile_options(MonIA PRIVATE /W4 /utf-8)
    if(BUILD_TESTING)
        target_compile_options(quoridor_tests PRIVATE /W4 /utf-8)
    endif()
endif()
