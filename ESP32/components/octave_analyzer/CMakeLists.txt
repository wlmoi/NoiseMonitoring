idf_component_register(
    SRCS "src/octave_analyzer.cpp"
    INCLUDE_DIRS "include"
    REQUIRES acoustic_math weighting_filters
)
