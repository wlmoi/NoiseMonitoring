idf_component_register(
    SRCS "src/calibration_engine.cpp"
    INCLUDE_DIRS "include"
    REQUIRES acoustic_math weighting_filters filter_optimizer octave_analyzer
)
