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
