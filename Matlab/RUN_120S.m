% Run this script in MATLAB to generate ALL 31 long WAVs with MATLAB itself,
% then validate the saved PCM files. Existing 120s tones will be overwritten.
root=fileparts(mfilename('fullpath')); addpath(fullfile(root,'matlab'));
generate_long_tones();
T120=validate_long_tones();
