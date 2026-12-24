# ctests contract and contract_peer: the files of data/online the game shares with its server (docs/DEVELOPMENT.md
# "The contract with the server") are the ones its manifest names, and the server's checkout has the same manifest.
#   cmake -P tests/contract_check.cmake             the check
#   cmake -DWRITE=1 -P tests/contract_check.cmake   writes the manifest anew, after a shared file changed
#   cmake -DPEER=1 -P tests/contract_check.cmake    compares with the checkout DW4_SERVER_DIR names (environment); without
#                                                   the variable it is skipped, with DW4_CONTRACT_STRICT=1 an error
# The manifest (contract.sha256) has the format of sha256sum: "<sha256>  <name>", sorted, LF. The contract's id is the
# first 12 digits of the manifest's own SHA-256. -DDIR=<folder> checks another folder than data/online.
cmake_minimum_required(VERSION 3.20)
if(NOT DIR)
  get_filename_component(DIR "${CMAKE_CURRENT_LIST_DIR}/../data/online" ABSOLUTE)
endif()
set(one_side session_values.txt stage_graph.json) # the game's own, the server's own
set(rewrite "cmake -DWRITE=1 -P tests/contract_check.cmake")

# What `a` has and `b` has not, line by line.
function(only_in a b out)
  string(REPLACE "\n" ";" left "${a}")
  string(REPLACE "\n" ";" right "${b}")
  set(lines "")
  foreach(line IN LISTS left)
    if(line AND NOT line IN_LIST right)
      string(APPEND lines "    ${line}\n")
    endif()
  endforeach()
  set(${out} "${lines}" PARENT_SCOPE)
endfunction()

file(GLOB names LIST_DIRECTORIES false RELATIVE "${DIR}" "${DIR}/*")
list(REMOVE_ITEM names contract.sha256 pin.txt ${one_side})
list(SORT names)
if(NOT names)
  message(FATAL_ERROR "contract: no files in ${DIR}")
endif()
# Every file with CR line ends at once, the manifest too (unless it is written anew anyway): a checkout from before the rule in
# .gitattributes has them in all it did not have to change.
set(crlf "")
foreach(name IN LISTS names ITEMS contract.sha256)
  if(name STREQUAL "contract.sha256" AND (WRITE OR NOT EXISTS "${DIR}/${name}"))
    continue()
  endif()
  file(READ "${DIR}/${name}" content)
  # (On Windows file(READ) leaves the CRs out: then the text is shorter than the file.)
  string(LENGTH "${content}" length)
  file(SIZE "${DIR}/${name}" size)
  if(NOT length EQUAL size OR content MATCHES "\r")
    string(APPEND crlf " data/online/${name}")
  endif()
endforeach()
if(crlf)
  message(FATAL_ERROR "contract: CR line ends in${crlf}\n  The bytes are LF in every checkout (.gitattributes), but git leaves an "
                      "unchanged file as it is when only that rule is new. Delete these files (save a changed one with LF instead), then\n"
                      "  git checkout --${crlf}")
endif()

set(text "")
foreach(name IN LISTS names)
  file(SHA256 "${DIR}/${name}" sum)
  string(APPEND text "${sum}  ${name}\n")
endforeach()
list(LENGTH names count)
string(SHA256 id "${text}")
string(SUBSTRING "${id}" 0 12 id)

if(WRITE)
  # (file(WRITE) would give CRLF on Windows.)
  file(CONFIGURE OUTPUT "${DIR}/contract.sha256" CONTENT "${text}" @ONLY NEWLINE_STYLE LF)
  message("contract: wrote ${id}, ${count} files")
  return()
endif()

set(written "")
if(EXISTS "${DIR}/contract.sha256")
  file(READ "${DIR}/contract.sha256" written)
endif()
if(NOT written STREQUAL text)
  only_in("${text}" "${written}" files)
  only_in("${written}" "${text}" manifest)
  message(FATAL_ERROR "contract: data/online is not what contract.sha256 names.\n  the files:\n${files}  the manifest:\n${manifest}"
                      "  A change on purpose needs the manifest anew (${rewrite}) and then the server's copies (its scripts/contract.ps1 -Pull).")
endif()

if(PEER)
  set(server "$ENV{DW4_SERVER_DIR}")
  set(strict "$ENV{DW4_CONTRACT_STRICT}")
  if(server STREQUAL "")
    if(strict STREQUAL "1")
      message(FATAL_ERROR "contract_peer: DW4_CONTRACT_STRICT=1 needs DW4_SERVER_DIR, a checkout of the server's repository")
    endif()
    message("contract_peer: skipped (DW4_SERVER_DIR, a checkout of the server's repository, is not set)")
    return()
  endif()
  file(TO_CMAKE_PATH "${server}" server)
  if(NOT EXISTS "${server}/data/online/contract.sha256")
    message(FATAL_ERROR "contract_peer: DW4_SERVER_DIR has no data/online/contract.sha256: ${server}")
  endif()
  file(READ "${server}/data/online/contract.sha256" other)
  if(NOT other STREQUAL text)
    only_in("${text}" "${other}" here)
    only_in("${other}" "${text}" there)
    message(FATAL_ERROR "contract_peer: the server has another contract.\n  here:\n${here}  there:\n${there}"
                        "  Pull this one there: scripts/contract.ps1 -Pull.")
  endif()
  message("contract_peer: ${id}, the server has the same")
  return()
endif()
message("contract: ${id}, ${count} files")
