function self_test()
% Synthetic/file-based checks only; no microphone measurement.
root=fileparts(fileparts(mfilename('fullpath'))); out=fullfile(root,'results','self_test');
if ~exist(out,'dir'), mkdir(out); end
file=fullfile(root,'wav','tones','tone_01000Hz_10s.wav');
R=analyze_wav(file,1000,1,[.2 .2],out); assert(abs(R.Peak_Hz-1000)<1 && R.DominantBand_Hz==1000 && R.SineFit_pct>99);
[x,fs]=audioread(file); bad=fullfile(out,'wrong_header_76800Hz.wav');
% Deliberately incorrect Fs metadata: 48 kHz samples labeled 76.8 kHz.
audiowrite(bad,x,76800,'BitsPerSample',16);
R=analyze_wav(bad,1000,1,[.2 .2],out); assert(abs(R.Peak_Hz-1600)<1 && R.DominantBand_Hz==1600 && strcmp(R.Flag{1},'FREQUENCY_OR_BAND_MISMATCH'));
file=fullfile(root,'wav','tones','tone_20000Hz_10s.wav');
R=analyze_wav(file,20000,1,[.2 .2],out); assert(R.DominantBand_Hz==20000 && R.EnergyAbove16k_pct>99);
file=fullfile(root,'wav','diagnostic','silence_30s.wav');
R=analyze_wav(file,NaN,1,[.2 .2],out); assert(strcmp(R.Flag{1},'SILENCE_OR_ZERO'));
fprintf('All four MATLAB self-tests passed. This is not hardware validation.\n');
end
