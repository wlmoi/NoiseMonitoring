function summary = analyze_sequence(file,offsetSeconds,channel,calOffset)
% offsetSeconds = time in recording at which playback sequence starts.
% Example: analyze_sequence('recordings/sequence_capture.wav',2.35,1)
% Determine offset manually from waveform; no automatic synchronization.
if nargin<2, offsetSeconds=0; end
if nargin<3, channel=1; end
if nargin<4, calOffset=NaN; end
root=fileparts(fileparts(mfilename('fullpath')));
S=readtable(fullfile(root,'sequence_schedule.csv')); info=audioinfo(file); fs=info.SampleRate;
assert(offsetSeconds>=0 && channel>=1 && channel<=info.NumChannels,'Invalid offset or channel');
assert(round((offsetSeconds+S.ToneEnd_s(end)-.5)*fs)<=info.TotalSamples,'Recording does not contain full sequence');
folder=fullfile(root,'results','sequence'); if ~exist(folder,'dir'), mkdir(folder); end
summary=table();
for k=1:height(S)
    i1=round((offsetSeconds+S.ToneStart_s(k)+.5)*fs)+1;
    i2=round((offsetSeconds+S.ToneEnd_s(k)-.5)*fs);
    x=audioread(file,[i1 i2]);
    name=fullfile(folder,sprintf('segment_%gHz.wav',S.Nominal_Hz(k)));
    audiowrite(name,x(:,channel),fs,'BitsPerSample',24);
    R=analyze_wav(name,S.Stimulus_Hz(k),1,[0 0],folder,calOffset);
    R.SourceChannel=channel;
    if isempty(summary), summary=R; else, summary=[summary;R]; end
end
writetable(summary,fullfile(folder,'sequence_summary.csv'));
end
