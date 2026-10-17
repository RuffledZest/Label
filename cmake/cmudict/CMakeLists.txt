# The CMU Pronouncing Dictionary (external/cmudict), zipped and embedded, for English lyrics
# (engine/vocal/english). Read at runtime with juce::ZipFile.

set(label_cmudict "${CMAKE_SOURCE_DIR}/external/cmudict/cmudict.dict")
set(label_cmudict_zip "${CMAKE_CURRENT_BINARY_DIR}/cmudict.zip")

add_custom_command(
    OUTPUT "${label_cmudict_zip}"
    COMMAND "${CMAKE_COMMAND}" -E chdir "${CMAKE_SOURCE_DIR}/external/cmudict"
            "${CMAKE_COMMAND}" -E tar cf "${label_cmudict_zip}" --format=zip cmudict.dict
    DEPENDS "${label_cmudict}"
    COMMENT "Zipping the English pronunciation dictionary"
    VERBATIM)

juce_add_binary_data(LabelEnglishData NAMESPACE LabelEnglish HEADER_NAME LabelEnglishData.h SOURCES "${label_cmudict_zip}")
