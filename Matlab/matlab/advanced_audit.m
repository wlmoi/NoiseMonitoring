function T = advanced_audit(mode)
% ADVANCED_AUDIT('verify') checks advanced stimuli and synthetic fixtures.
% ADVANCED_AUDIT('capture') audits user captures; no synthetic substitution.
% Base MATLAB. Analysis_Fs can be overridden by independently measured clock.
if nargin<1, mode='verify'; end
root=fileparts(fileparts(mfilename('fullpath'))); B=band_definition(); T=table();
if strcmp(mode,'verify')
    out=fullfile(root,'results','matlab_advanced'); if ~exist(out,'dir'), mkdir(out); end
    files={'advanced_stimuli.csv','fixture_manifest.csv'};
    for g=1:2
        M=readtable(fullfile(root,files{g}),'TextType','char');
        for k=1:height(M)
            R=one(fullfile(root,M.File{k}),M.Target_Hz(k),1,4,NaN,B);
            R.DataType={files{g}}; R.ExpectedFlag=M.ExpectedFlag(k); R.RegressionPass=strcmp(R.Flag{1},M.ExpectedFlag{k});
            if g==1, R.RegressionPass=R.RegressionPass && abs(R.FFT_Peak_Hz-R.Target_Hz)<=.125 && R.TargetEnergy_pct>=99.9 && abs(R.RMS_dBFS+3.5103)<=.02; end
            T=[T;R]; %#ok<AGROW>
        end
    end
    writetable(T,fullfile(out,'summary.csv')); disp(T); assert(all(T.RegressionPass),'Advanced regression failed');
elseif strcmp(mode,'capture')
    out=fullfile(root,'results','matlab_capture'); if ~exist(out,'dir'), mkdir(out); end
    M=readtable(fullfile(root,'capture_plan.csv'),'TextType','char');
    for k=1:height(M)
        for j=1:2
            if j==1, file=M.DUT{k}; rate=M.DUT_MeasuredFs_Hz(k); label='DUT'; else, file=M.Reference{k}; rate=M.REF_MeasuredFs_Hz(k); label='REF'; end
            if iscell(rate), rate=str2double(rate{1}); elseif ischar(rate), rate=str2double(rate); end
            if isempty(rate), rate=NaN; end
            try
                if isempty(file)||~isfile(fullfile(root,file)), R=blank(file,M.Target_Hz(k),'NOT_TESTED','Capture not supplied');
                else, R=one(fullfile(root,file),M.Target_Hz(k),M.Start_s(k),M.Duration_s(k),rate,B); end
            catch ME, R=blank(file,M.Target_Hz(k),'INPUT_ERROR',ME.message); end
            R.Test_ID=M.Test_ID(k); R.Source={label}; T=[T;R]; %#ok<AGROW>
        end
    end
    writetable(T,fullfile(out,'summary.csv')); disp(T);
else, error('Use verify or capture'); end
end
function R=blank(file,target,flag,note)
R=table({file},target,NaN,NaN,NaN,NaN,NaN,NaN,NaN,NaN,NaN,NaN,NaN,NaN,{flag},{note},'VariableNames',{'File','Target_Hz','Header_Fs_Hz','Analysis_Fs_Hz','FFT_Bin_Hz','FFT_Peak_Hz','Error_pct','DominantBand_Hz','TargetEnergy_pct','RMS_dBFS','NearClip_pct','SineFit_pct','Above16k_pct','DC_FS','Flag','Note'});
end
function R=one(file,target,start,duration,rate,B)
[y,fs]=audioread(file); assert(size(y,2)==1,'Mono WAV required');
if ~isfinite(rate), rate=fs; end
assert(rate>0 && start>=0 && duration>=.5,'Invalid analysis window or rate');
a=round(start*rate)+1; n=round(duration*rate); assert(a+n-1<=numel(y),'Window outside recording');
x=y(a:a+n-1); R=blank(file,target,'',''); R.Header_Fs_Hz=fs; R.Analysis_Fs_Hz=rate; R.FFT_Bin_Hz=rate/n;
R.DC_FS=mean(x); R.NearClip_pct=100*mean(abs(x)>=.999); x=x-R.DC_FS;
rmsVal=sqrt(mean(x.^2)); R.RMS_dBFS=20*log10(max(rmsVal,1e-15));
w=.5-.5*cos(2*pi*(0:n-1)'/(n-1)); X=fft(x.*w); P=abs(X(1:floor(n/2)+1)).^2; P(2:end)=2*P(2:end); if mod(n,2)==0,P(end)=P(end)/2;end
f=(0:numel(P)-1)'*rate/n; E=nan(height(B),1); valid=B.Upper_Hz<=rate/2;
for k=find(valid)', E(k)=sum(P(f>=B.Lower_Hz(k)&f<B.Upper_Hz(k))); end
b=find(target>=B.Lower_Hz & target<B.Upper_Hz,1); total=sum(P);
if total>0 && rmsVal>1e-10
    [~,j]=max(P(2:end)); j=j+1; R.FFT_Peak_Hz=f(j); R.Error_pct=100*(f(j)-target)/target;
    ids=find(valid); if ~isempty(ids), [~,k]=max(E(ids)); R.DominantBand_Hz=B.Nominal_Hz(ids(k)); end
    if ~isempty(b), R.TargetEnergy_pct=100*E(b)/total; end
    R.Above16k_pct=100*sum(P(f>=16000))/total;
    m=min(n,round(rate)); t=(0:m-1)'/rate; z=x(1:m); df=rate/n;
    lo=max(.01,f(j)-df); hi=min(rate/2,f(j)+df);
    freq=fminbnd(@(q) fiterr(q,t,z),lo,hi); R.SineFit_pct=100*(1-fiterr(freq,t,z)/max(mean((z-mean(z)).^2),1e-30));
end
if target>=rate/2 || (~isempty(b)&&~valid(b)), flag='BAND_UNAVAILABLE';
elseif rmsVal<=1e-10, flag='NO_SIGNAL';
elseif R.NearClip_pct>0, flag='CLIPPING';
elseif abs(R.Error_pct)>1 || isempty(b) || R.DominantBand_Hz~=B.Nominal_Hz(b), flag='FREQUENCY_MISMATCH';
elseif R.SineFit_pct<95, flag='DISTORTION_OR_INTERFERENCE';
else, flag='TONE_OK'; end
R.Flag={flag};
end
function e=fiterr(q,t,z)
D=[sin(2*pi*q*t),cos(2*pi*q*t),ones(size(t))]; e=mean((z-D*(D\z)).^2);
end
