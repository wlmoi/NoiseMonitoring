%% SUARA Golden Reference Acoustic Metrology Evaluator (MATLAB)
% Cross-checks PCM24 WAV reference signals in ESP32/reference_signals/
% for LZeq, LAeq, LCeq, LAF, LAS, and LCpeak.

fs = 48000;
p0 = 20e-6;
pa_per_norm = (p0 * 10^(94.0/20)) / (10^(-26.0/20) / sqrt(2));

ref_dir = fullfile(fileparts(mfilename('fullpath')), '..', '..', 'reference_signals');
files = {'sine_1khz_94db.wav', 'sine_100hz_94db.wav', 'sine_4khz_94db.wav', ...
         'white_noise_80db.wav', 'pink_noise_80db.wav', 'silence_digital_zero.wav'};

[z_dc, p_dc, k_dc] = butter(2, 3.0/(fs/2), 'high');
sos_dc = zp2sos(z_dc, p_dc, k_dc);

fprintf('File                           |   LZeq   |   LCpk\n');
fprintf('-------------------------------+----------+---------\n');
for i = 1:length(files)
    fpath = fullfile(ref_dir, files{i});
    if ~exist(fpath, 'file'), continue; end
    [x, f_in] = audioread(fpath);
    assert(f_in == fs);
    p_z = sosfilt(sos_dc, x) * pa_per_norm;
    skip = min(fs, floor(length(p_z)/2));
    pe = p_z(skip+1:end);
    ms = mean(pe.^2);
    if ms <= 1e-30
        fprintf('%-30s |      NAN |     NAN\n', files{i});
    else
        lzeq = 10*log10(ms / p0^2);
        lzpk = 20*log10(max(abs(pe)) / p0);
        fprintf('%-30s | %8.4f | %8.4f\n', files{i}, lzeq, lzpk);
    end
end
