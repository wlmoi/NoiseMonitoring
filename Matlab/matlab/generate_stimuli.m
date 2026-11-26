function generate_stimuli()
% Regenerate all stimulus WAVs and manifests. Base MATLAB only.
root = fileparts(fileparts(mfilename('fullpath')));
fs = 48000; peak = 10^(-0.5/20); B = band_definition();
for d = {'wav/tones','wav/diagnostic','recordings','results'}
    if ~exist(fullfile(root,d{1}),'dir'), mkdir(fullfile(root,d{1})); end
end
names = {}; freq = []; durations = []; types = {}; peakdb = [];
for k=1:height(B)
    name = sprintf('tones/tone_%sHz_10s.wav',tone_label(B.Nominal_Hz(k)));
    put(name,tone(B.Nominal_Hz(k),10,peak),B.Nominal_Hz(k),'nominal_center',-0.5);
end
for f=[1000 1600 4000 10000 20000]
    name = sprintf('diagnostic/nominal_%05dHz_120s.wav',f);
    put(name,tone(f,120,peak),f,'nominal_long',-0.5);
end
for level=[-30 -18 -12 -6]
    name = sprintf('diagnostic/level_01000Hz_m%02ddBFS_10s.wav',-level);
    put(name,tone(1000,10,10^(level/20)),1000,'level_step',level);
end
put('diagnostic/silence_30s.wav',zeros(30*fs,1),NaN,'silence',-Inf);
x = (tone(1000,10,peak)+tone(4000,10,peak))/2;
put('diagnostic/two_tone_1000_4000Hz_10s.wav',x,NaN,'two_tone',NaN);
% 5 s active, 2 s silence per band; schedule starts at 0 s.
seq = zeros(height(B)*7*fs,1);
start = (0:height(B)-1)'*7; stop = start+5;
for k=1:height(B)
    ix = start(k)*fs+(1:5*fs);
    seq(ix) = tone(B.Nominal_Hz(k),5,peak);
end
put('diagnostic/sequence_all_bands_217s.wav',seq,NaN,'sequence',-0.5);
writetable(table(B.Nominal_Hz,B.Nominal_Hz,start,stop,'VariableNames', ...
    {'Nominal_Hz','Stimulus_Hz','ToneStart_s','ToneEnd_s'}),fullfile(root,'sequence_schedule.csv'));
writetable(table(names,freq,durations,types,peakdb,'VariableNames', ...
    {'WAV_Relative','Expected_Hz','Duration_s','Type','Peak_dBFS'}),fullfile(root,'stimulus_manifest.csv'));
writetable(B,fullfile(root,'band_definition.csv'));
fprintf('Stimuli regenerated in %s\n',fullfile(root,'wav'));
    function name=tone_label(f)
        if f==fix(f), name=sprintf('%05d',f); else, name=strrep(sprintf('%04.1f',f),'.','p'); end
    end
    function y=tone(f,seconds,a)
        t=(0:round(seconds*fs)-1)'/fs;
        y=a*sin(2*pi*f*t); m=round(.05*fs);
        r=.5-.5*cos(pi*(0:m-1)'/(m-1));
        y(1:m)=y(1:m).*r; y(end-m+1:end)=y(end-m+1:end).*flipud(r);
    end
    function put(name,y,f,kind,lev)
        audiowrite(fullfile(root,'wav',name),y,fs,'BitsPerSample',16);
        names{end+1,1}=name; freq(end+1,1)=f; durations(end+1,1)=numel(y)/fs;
        types{end+1,1}=kind; peakdb(end+1,1)=lev;
    end
end
