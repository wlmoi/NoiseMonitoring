%% SUARA Reference Signal Generator (MATLAB Reference)
% Generates deterministic 48 kHz 24-bit WAV acoustic verification signals
% using exact AES17 sine-wave dBFS scaling (-26 dBFS = 94 dB SPL nominal INMP441).
% WARNING: Digital playback amplitude does not establish a known physical SPL.

fs = 48000;
p0 = 20e-6;
sens_dbfs = -26.0;
ref_spl = 94.0;
pa_per_norm = (p0 * 10^(ref_spl/20)) / (10^(sens_dbfs/20) / sqrt(2));

out_dir = fullfile(fileparts(mfilename('fullpath')), '..', '..', 'reference_signals');
if ~exist(out_dir, 'dir'), mkdir(out_dir); end

spl_to_peak = @(spl) (p0 * 10^(spl/20) / pa_per_norm) * sqrt(2);

t3 = (0:(3*fs-1))' / fs;
audiowrite(fullfile(out_dir, 'matlab_sine_1khz_94db.wav'), spl_to_peak(94.0) * sin(2*pi*1000*t3), fs, 'BitsPerSample', 24);
audiowrite(fullfile(out_dir, 'matlab_sine_100hz_94db.wav'), spl_to_peak(94.0) * sin(2*pi*100*t3), fs, 'BitsPerSample', 24);

rng(42);
w = randn(3*fs, 1); w = (w - mean(w)) / std(w);
audiowrite(fullfile(out_dir, 'matlab_white_80db.wav'), w * (p0 * 10^(80/20) / pa_per_norm), fs, 'BitsPerSample', 24);

fprintf('MATLAB reference signals written to %s\n', out_dir);
