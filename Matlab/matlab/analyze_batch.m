function summary = analyze_batch(channel,trimSeconds,calOffset)
% Copy recorded WAVs into recordings/ using stimulus basenames exactly.
% Only individual stimuli are processed; use analyze_sequence for a sequence.
if nargin<1, channel=1; end
if nargin<2, trimSeconds=[1 1]; end
if nargin<3, calOffset=NaN; end
root=fileparts(fileparts(mfilename('fullpath')));
M=readtable(fullfile(root,'stimulus_manifest.csv'),'TextType','char');
summary=table(); skipped=0;
for i=1:height(M)
    [~,name,ext]=fileparts(M.WAV_Relative{i});
    if strcmp(M.Type{i},'sequence'), continue; end
    file=fullfile(root,'recordings',[name ext]);
    if ~isfile(file), skipped=skipped+1; continue; end
    R=analyze_wav(file,M.Expected_Hz(i),channel,trimSeconds,fullfile(root,'results','batch'),calOffset);
    if isempty(summary), summary=R; else, summary=[summary;R]; end
end
if ~isempty(summary), writetable(summary,fullfile(root,'results','batch_summary.csv')); end
fprintf('%d recordings analyzed; %d missing (not substituted with reference WAVs).\n',height(summary),skipped);
end
