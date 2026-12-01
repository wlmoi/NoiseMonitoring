% Validate the included 120-second WAVs without overwriting them.
root=fileparts(mfilename('fullpath')); addpath(fullfile(root,'matlab'));
T120=validate_long_tones();
