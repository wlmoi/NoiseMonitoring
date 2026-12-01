function R = analyze_wav(file,expectedHz,channel,trimSeconds,outDir,calOffset)
% Analyze actual recorded PCM, not merely the playback stimulus.
% Example: analyze_wav('capture.wav',1000,1,[1 1]);
% calOffset is optional measured dB SPL minus digital RMS dBFS; never guessed.
if nargin<2 || isempty(expectedHz), expectedHz=NaN; end
if nargin<3 || isempty(channel), channel=1; end
if nargin<4 || isempty(trimSeconds), trimSeconds=[0.2 0.2]; end
if nargin<5 || isempty(outDir), outDir=fullfile(fileparts(fileparts(mfilename('fullpath'))),'results'); end
if nargin<6 || isempty(calOffset), calOffset=NaN; end
assert(isscalar(expectedHz) && (isnan(expectedHz)||expectedHz>0),'Invalid expected frequency');
assert(numel(trimSeconds)==2 && all(trimSeconds>=0),'Use [trimStart trimEnd] in seconds');
[x,fs]=audioread(file); assert(channel>=1 && channel<=size(x,2) && mod(channel,1)==0,'Channel unavailable');
x=x(:,channel); i1=round(trimSeconds(1)*fs)+1; i2=numel(x)-round(trimSeconds(2)*fs);
assert(i2-i1+1>=fs/2,'Need at least 0.5 s of usable recording'); x=x(i1:i2);
dc=mean(x); clipPct=100*mean(abs(x)>=0.999); maxAbs=max(abs(x));
x=x-dc; rmsFS=sqrt(mean(x.^2)); level=20*log10(max(rmsFS,realmin));
% Welch-like one-sided PSD, periodic Hann, 50% overlap, up to 4 s blocks.
L=min(4*fs,numel(x)); hop=max(1,floor(L/2)); NFFT=2^nextpow2(L);
w=.5-.5*cos(2*pi*(0:L-1)'/L); f=(0:NFFT/2)'*fs/NFFT;
P=zeros(size(f)); count=0;
for first=1:hop:numel(x)-L+1
    X=fft(x(first:first+L-1).*w,NFFT);
    q=abs(X(1:NFFT/2+1)).^2/(fs*sum(w.^2)); q(2:end-1)=2*q(2:end-1);
    P=P+q; count=count+1;
end
P=P/count; df=fs/NFFT; Pbin=P*df;
% Bin integration (rectangular frequency assignment), not a physical filter bank.
B=band_definition(); E=nan(height(B),1); fullBand=B.Upper_Hz<=fs/2;
for k=1:height(B)
    if fullBand(k), E(k)=sum(Pbin(f>=B.Lower_Hz(k)&f<B.Upper_Hz(k))); end
end
bandLevel=10*log10(max(E,realmin)); bandLevel(~fullBand)=NaN;
valid=find(fullBand & isfinite(E)); domBand=NaN;
if ~isempty(valid) && rmsFS>1e-10, [~,k]=max(E(valid)); domBand=B.Nominal_Hz(valid(k)); end
expectedBand=NaN; k=find(expectedHz>=B.Lower_Hz & expectedHz<B.Upper_Hz,1);
if ~isempty(k), expectedBand=B.Nominal_Hz(k); end
peakHz=NaN; fitPct=NaN; residual_dB=NaN; errorPct=NaN; expectedFitPct=NaN;
if rmsFS>1e-10
    [~,j0]=max(P(2:end)); j=j0+1; delta=0;
    if j>2 && j<numel(P)
        a=log(max(P(j-1:j+1),realmin)); den=a(1)-2*a(2)+a(3);
        if den~=0, delta=max(-.5,min(.5,.5*(a(1)-a(3))/den)); end
    end
    peakHz=(j-1+delta)*df;
    % Fit a sine on <= 1 s of steady samples. Frequency refined locally.
    M=min(fs,numel(x)); s=floor((numel(x)-M)/2)+1; y=x(s:s+M-1); t=(0:M-1)'/fs;
    lo=max(df/10,peakHz-df); hi=min(fs/2-1e-6,peakHz+df);
    if hi>lo
        peakHz=fminbnd(@(q) fit_error(q,t,y),lo,hi,optimset('TolX',1e-5,'Display','off'));
    end
    [~,yh]=fit_error(peakHz,t,y); res=mean((y-yh).^2); total=mean((y-mean(y)).^2);
    fitPct=100*(1-res/max(total,realmin)); residual_dB=10*log10(max(res,realmin)/max(total,realmin));
    if isfinite(expectedHz) && expectedHz<fs/2
        errorPct=100*(peakHz-expectedHz)/expectedHz;
        [~,ye]=fit_error(expectedHz,t,y); expectedFitPct=100*(1-mean((y-ye).^2)/max(total,realmin));
    end
else
    M=min(fs,numel(x)); s=1; y=x(1:M); t=(0:M-1)'/fs; yh=zeros(M,1);
end
hfPct=100*sum(Pbin(f>=16000))/max(sum(Pbin),realmin);
% Approximate A-weighting via sampled analytical response, not an IEC SLM.
f2=f.^2; ra=(12194^2*f2.^2)./((f2+20.6^2).*sqrt((f2+107.7^2).*(f2+737.9^2)).*(f2+12194^2));
A=20*log10(max(ra,realmin))+2.0; A(1)=-Inf;
levelA=10*log10(max(sum(Pbin.*10.^(A/10)),realmin));
if ~isfinite(calOffset), spl=NaN; splA=NaN; else, spl=level+calOffset; splA=levelA+calOffset; end
flag='REVIEW';
if rmsFS<=1e-10, flag='SILENCE_OR_ZERO';
elseif clipPct>0, flag='CHECK_CLIPPING';
elseif ~isfinite(expectedHz), flag='NO_SINGLE_TONE_TARGET';
elseif expectedHz>=fs/2, flag='TARGET_AT_OR_ABOVE_NYQUIST';
elseif ~isempty(k) && ~fullBand(k), flag='EXPECTED_BAND_TRUNCATED';
elseif abs(errorPct)>1 || (isfinite(expectedBand)&&domBand~=expectedBand), flag='FREQUENCY_OR_BAND_MISMATCH';
elseif fitPct<95, flag='CHECK_WAVEFORM_DISTORTION';
else, flag='DIGITAL_CHECK_OK'; end
R=table({char(file)},fs,channel,numel(x)/fs,expectedHz,peakHz,errorPct,expectedBand,domBand,level,levelA,spl,splA,dc,maxAbs,clipPct,fitPct,expectedFitPct,residual_dB,hfPct,{flag}, ...
 'VariableNames',{'File','Fs_Hz','Channel','Analyzed_s','Expected_Hz','Peak_Hz','FrequencyError_pct','ExpectedBand_Hz','DominantBand_Hz','RMS_dBFS','AWeighted_dBFS','Estimated_SPL_dB','Estimated_SPL_dBA','DC_FS','Peak_FS','Clipped_pct','SineFit_pct','ExpectedSineFit_pct','Residual_dB','EnergyAbove16k_pct','Flag'});
if ~exist(outDir,'dir'), mkdir(outDir); end
[~,name]=fileparts(file); prefix=fullfile(outDir,sprintf('%s_ch%d',name,channel));
writetable(R,[prefix '_summary.csv']);
B.Energy_FS2=E; B.Level_dBFS=bandLevel; B.FullBand=fullBand; B.Estimated_SPL_dB=bandLevel+calOffset;
writetable(B,[prefix '_bands.csv']);
fig=figure('Visible','off','Color','w','Position',[50 50 1100 850]);
subplot(3,1,1); ref=peakHz; if ~isfinite(ref), ref=1000; end
K=min(numel(t),max(20,round(8*fs/ref))); plot(t(1:K)*1000,y(1:K),'b'); hold on; plot(t(1:K)*1000,yh(1:K),'r--'); grid on; xlabel('Time (ms)'); ylabel('Normalized PCM'); legend('Captured','Sine fit'); title(sprintf('Waveform | %.2f Hz | fit %.2f%%',peakHz,fitPct));
subplot(3,1,2); plot(f,10*log10(max(P,realmin))); grid on; xlim([0 fs/2]); ylim_auto(); xlabel('Frequency (Hz)'); ylabel('PSD (dBFS/Hz)'); title(sprintf('Spectrum | Fs = %d Hz | HF energy %.2f%%',fs,hfPct));
subplot(3,1,3); q=bandLevel; q(~isfinite(q))=NaN; q=max(q,-150); q(~fullBand)=NaN; bar(1:height(B),q+150,'BaseValue',0); upper=max([1; q(isfinite(q))+150]); ylim([0 upper+5]); grid on; set(gca,'XTick',1:height(B),'XTickLabel',cellstr(num2str(B.Nominal_Hz)),'XTickLabelRotation',45); yt=get(gca,'YTick'); set(gca,'YTickLabel',cellstr(num2str(yt(:)-150))); ylabel('Band level (dBFS)'); xlabel('Nominal band (Hz)'); title('1/3-octave FFT energy | display floor -150 dBFS');
print(fig,[prefix '_plots.png'],'-dpng','-r150'); close(fig); disp(R);
end
function [err,yh]=fit_error(f,t,y)
D=[sin(2*pi*f*t),cos(2*pi*f*t),ones(size(t))]; yh=D*(D\y); err=mean((y-yh).^2);
end
function ylim_auto()
a=ylim; if a(2)-a(1)>150, ylim([a(2)-150 a(2)]); end
end
