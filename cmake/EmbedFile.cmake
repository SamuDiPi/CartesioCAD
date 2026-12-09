# Scrive un file come array di byte C++ da includere: cmake -DINPUT=... -DOUTPUT=... -DNAME=... -P EmbedFile.cmake
# (i letterali di testo lunghi non passano con tutti i compilatori; l'array sì).
file(READ "${INPUT}" hex HEX)
string(LENGTH "${hex}" length)
if(length EQUAL 0)
    message(FATAL_ERROR "${INPUT} è vuoto")
endif()
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
# A capo ogni 32 byte, per non avere una riga lunghissima.
string(REGEX REPLACE "((0x[0-9a-f][0-9a-f],){32})" "\\1\n" bytes "${bytes}")
file(WRITE "${OUTPUT}.tmp" "// Generato da cmake/EmbedFile.cmake a partire da ${INPUT}: non modificare.\nstatic const unsigned char ${NAME}[] = {\n${bytes}\n};\n")
file(COPY_FILE "${OUTPUT}.tmp" "${OUTPUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${OUTPUT}.tmp")
