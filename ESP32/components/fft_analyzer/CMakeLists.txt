idf_component_register(
    SRCS "src/fft_analyzer.cpp"
    INCLUDE_DIRS "include"
    REQUIRES acoustic_math
    PRIV_REQUIRES espressif__esp-dsp
)
