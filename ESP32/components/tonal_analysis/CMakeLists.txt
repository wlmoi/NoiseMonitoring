idf_component_register(
    SRCS "src/tonal_analysis.cpp"
    INCLUDE_DIRS "include"
    REQUIRES acoustic_math octave_analyzer
)
