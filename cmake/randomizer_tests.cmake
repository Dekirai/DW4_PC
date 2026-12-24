# The parts of the randomizer's rules 2 that stand on their own and their tests.
# The game does not use them yet, so they are compiled into the tests only;
# once the engine calls them, src/engine/randomizer_loot.cpp goes into
# dw4_engine and src/game/randomizer_table.cpp into dw4_game.
# Included by the root CMakeLists.txt with BUILD_TESTING.
if(NOT DEFINED DW4_TEST_DATA)
  set(DW4_TEST_DATA "" CACHE PATH "Game data for the online engine scenarios (optional)") # (as in the root file, which sets it further down)
endif()

# The loot of each place and the start weapons: tables, dealing, 20 pinned seeds;
# with the game data the prices, the drop lists and the value of 10,000 seeds.
add_executable(dw4_randomizer_loot_tests tests/randomizer_loot_tests.cpp src/engine/randomizer_loot.cpp)
target_link_libraries(dw4_randomizer_loot_tests PRIVATE dw4_engine)
add_test(NAME randomizer_loot COMMAND dw4_randomizer_loot_tests "${CMAKE_CURRENT_SOURCE_DIR}/tests/randomizer_rules2.txt" "${DW4_TEST_DATA}")

# The options as numbers and the table of their names and texts, which the website reads as a file.
add_executable(dw4_randomizer_table_tests tests/randomizer_table_tests.cpp src/game/randomizer_table.cpp)
target_include_directories(dw4_randomizer_table_tests PRIVATE src/game include)
add_test(NAME randomizer_table COMMAND dw4_randomizer_table_tests "${CMAKE_CURRENT_SOURCE_DIR}/data/randomizer/options.json")

# Every arrangement of the dungeon entrances can be finished: a calculation over the campaign driver's lists.
add_executable(dw4_randomizer_solver_tests tests/randomizer_solver_tests.cpp src/game/campaign.cpp src/game/test_path.cpp)
target_include_directories(dw4_randomizer_solver_tests PRIVATE src/game)
target_link_libraries(dw4_randomizer_solver_tests PRIVATE dw4_engine)
add_test(NAME randomizer_solver COMMAND dw4_randomizer_solver_tests)
