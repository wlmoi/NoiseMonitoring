function generate_long_tones()
% Generate 31 individual 120-second nominal third-octave tones in MATLAB.
% Output is PCM16, mono, 48 kHz, -0.5 dBFS nominal peak, 50 ms fade.
root=fileparts(fileparts(mfilename('fullpath')));
out=fullfile(root,'wav','tones_120s'); if ~exist(out,'dir'), mkdir(out); end
B=band_definition(); fs=48000; seconds=120; A=10^(-0.5/20);
t=(0:fs*seconds-1)'/fs; m=round(.05*fs);
r=.5-.5*cos(pi*(0:m-1)'/(m-1));
for k=1:height(B)
    f=B.Nominal_Hz(k); label=strrep(sprintf('%g',f),'.','p');
    y=A*sin(2*pi*f*t);
    y(1:m)=y(1:m).*r; y(end-m+1:end)=y(end-m+1:end).*flipud(r);
    % Explicit rounding to signed PCM16; avoid implementation-dependent scaling.
    pcm=int16(round(32768*y));
    name=sprintf('tone_%sHz_120s.wav',label);
    audiowrite(fullfile(out,name),pcm,fs,'BitsPerSample',16);
    fprintf('Generated %s\n',name);
end
end
