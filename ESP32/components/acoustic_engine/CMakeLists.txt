idf_component_register(
    SRCS "src/acoustic_engine.cpp"
    INCLUDE_DIRS "include"
    REQUIRES
        acoustic_math
        weighting_filters
        time_weighting
        octave_analyzer
        fft_analyzer
        waveform
        statistical_acoustics
        exposure_analysis
        noise_floor
        event_detector
        tonal_analysis
        filter_optimizer
        calibration
        uncertainty
)
