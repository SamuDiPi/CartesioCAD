# Copia accanto all'eseguibile tutte le DLL necessarie (Qt, runtime MinGW, dipendenze),
# così l'exe si avvia con un doppio clic anche fuori da MSYS2.
#
# Uso (in modalità script):
#   cmake -DEXE=<CartesioCAD.exe> -DPLATFORM_PLUGIN=<qwindows.dll> -DSEARCH_DIRS=<dir;dir>
#         -DOBJDUMP=<objdump.exe> -P DeployWindows.cmake

if(POLICY CMP0207)
    cmake_policy(SET CMP0207 NEW)
endif()

foreach(var EXE PLATFORM_PLUGIN SEARCH_DIRS OBJDUMP)
    if(NOT ${var})
        message(FATAL_ERROR "DeployWindows: manca la variabile ${var}")
    endif()
endforeach()

get_filename_component(dest "${EXE}" DIRECTORY)

# Plugin di piattaforma: Qt lo cerca in <cartella dell'exe>/platforms.
file(MAKE_DIRECTORY "${dest}/platforms")
file(COPY "${PLATFORM_PLUGIN}" DESTINATION "${dest}/platforms")
get_filename_component(plugin_name "${PLATFORM_PLUGIN}" NAME)

# Plugin TLS di Windows (Schannel) per gli aggiornamenti in HTTPS: Qt lo cerca in <cartella dell'exe>/tls.
set(tls_module "")
if(TLS_PLUGIN AND EXISTS "${TLS_PLUGIN}")
    file(MAKE_DIRECTORY "${dest}/tls")
    file(COPY "${TLS_PLUGIN}" DESTINATION "${dest}/tls")
    get_filename_component(tls_name "${TLS_PLUGIN}" NAME)
    set(tls_module "${dest}/tls/${tls_name}")
endif()

set(CMAKE_GET_RUNTIME_DEPENDENCIES_PLATFORM "windows+pe")
set(CMAKE_GET_RUNTIME_DEPENDENCIES_TOOL "objdump")
set(CMAKE_GET_RUNTIME_DEPENDENCIES_COMMAND "${OBJDUMP}")

# Le dipendenze si cercano prima accanto al file che le usa: da una cartella dove le DLL sono già state copiate si
# riprenderebbero quelle vecchie (Qt di due versioni insieme, OpenSSL non più usata). Quindi si parte da copie in
# una cartella vuota, e le DLL arrivano sempre da SEARCH_DIRS.
string(RANDOM LENGTH 12 suffix)
set(clean "${dest}/.deploy-${suffix}")
file(MAKE_DIRECTORY "${clean}")
get_filename_component(exe_name "${EXE}" NAME)
set(modules "")
foreach(module "${dest}/platforms/${plugin_name}" ${tls_module})
    file(COPY "${module}" DESTINATION "${clean}")
    get_filename_component(name "${module}" NAME)
    list(APPEND modules "${clean}/${name}")
endforeach()
file(COPY "${EXE}" DESTINATION "${clean}")

file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${clean}/${exe_name}"
    MODULES ${modules}
    RESOLVED_DEPENDENCIES_VAR deps
    UNRESOLVED_DEPENDENCIES_VAR unresolved
    CONFLICTING_DEPENDENCIES_PREFIX conflict
    DIRECTORIES ${SEARCH_DIRS}
    PRE_EXCLUDE_REGEXES "^api-ms-" "^ext-ms-"
    POST_EXCLUDE_REGEXES "[/\\\\][Ww][Ii][Nn][Dd][Oo][Ww][Ss][/\\\\]"
)

file(REMOVE_RECURSE "${clean}")

# La stessa DLL in più cartelle: si prende la prima trovata.
foreach(name IN LISTS conflict_FILENAMES)
    list(GET conflict_${name} 0 first)
    list(APPEND deps "${first}")
endforeach()
if(NOT deps)
    message(FATAL_ERROR "DeployWindows: nessuna DLL trovata")
endif()

list(LENGTH deps count)
foreach(dll IN LISTS deps)
    file(COPY "${dll}" DESTINATION "${dest}")
endforeach()

# DLL di una compilazione precedente che non servono più. WebView2Loader.dll è caricata a richiesta: non compare fra
# le dipendenze e la copia CMakeLists.txt.
set(wanted "WebView2Loader.dll")
foreach(dll IN LISTS deps)
    get_filename_component(name "${dll}" NAME)
    list(APPEND wanted "${name}")
endforeach()
list(TRANSFORM wanted TOLOWER)
file(GLOB present "${dest}/*.dll")
foreach(dll IN LISTS present)
    get_filename_component(name "${dll}" NAME)
    string(TOLOWER "${name}" lower)
    if(NOT lower IN_LIST wanted)
        file(REMOVE "${dll}")
        message(STATUS "DeployWindows: tolta ${name}, non serve più")
    endif()
endforeach()

message(STATUS "DeployWindows: ${count} DLL copiate in ${dest}")
