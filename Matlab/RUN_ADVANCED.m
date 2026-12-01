% Verify advanced digital files, then audit only supplied recordings.
root=fileparts(mfilename('fullpath')); addpath(fullfile(root,'matlab'));
advanced_audit('verify');
advanced_audit('capture');
