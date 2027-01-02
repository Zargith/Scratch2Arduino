# Run by CPack before the macOS .dmg is made (CPACK_PRE_BUILD_SCRIPTS): signs Emboite.app ad
# hoc ("-": no certificate). The linker signs the executable alone; arduino-cli, emboite-cli and the block
# editor are added to the bundle afterwards, and an unsigned bundle downloaded from the Internet is
# reported as "damaged". Signed ad hoc, it is only from an "unidentified developer" (Open Anyway).
file(GLOB_RECURSE _emb_plists LIST_DIRECTORIES false "${CPACK_TEMPORARY_INSTALL_DIRECTORY}/*Emboite.app/Contents/Info.plist")
if(NOT _emb_plists)
    message(FATAL_ERROR "Emboite.app not found in ${CPACK_TEMPORARY_INSTALL_DIRECTORY}")
endif()
foreach(_emb_plist IN LISTS _emb_plists)
    get_filename_component(_emb_contents "${_emb_plist}" DIRECTORY)
    get_filename_component(_emb_app "${_emb_contents}" DIRECTORY)
    message(STATUS "Signing ${_emb_app} (ad hoc)")
    execute_process(COMMAND codesign --force --deep --sign - "${_emb_app}" RESULT_VARIABLE _emb_result)
    if(NOT _emb_result EQUAL 0)
        message(FATAL_ERROR "codesign failed on ${_emb_app}")
    endif()
    execute_process(COMMAND codesign --verify --deep --strict "${_emb_app}" RESULT_VARIABLE _emb_result)
    if(NOT _emb_result EQUAL 0)
        message(FATAL_ERROR "the signature of ${_emb_app} does not verify")
    endif()
endforeach()
