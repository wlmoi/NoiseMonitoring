% Run in MATLAB. Validates shipped WAVs and produces actual FFT plots.
root=fileparts(mfilename('fullpath')); addpath(fullfile(root,'matlab'));
T=validate_reference();
% Detailed digital reference analysis (waveform, FFT, 1/3 octave):
analyze_wav(fullfile(root,'wav','tones','tone_01000Hz_10s.wav'),1000,1,[1 1],fullfile(root,'results','reference'));
% Hardware recordings: uncomment or run after adding real PCM WAV files.
% analyze_wav(fullfile(root,'recordings','capture_1k.wav'),1000,1,[1 1]);
% analyze_batch();
% analyze_sequence(fullfile(root,'recordings','sequence_capture.wav'),0,1);
% self_test();
% generate_stimuli(); % Optional; regenerates the WAVs already included.
