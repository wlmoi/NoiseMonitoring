function T = validate_reference()
% Validate actual shipped WAV files, not synthesized arrays. Base MATLAB.
root=fileparts(fileparts(mfilename('fullpath')));
B=band_definition(); M=readtable(fullfile(root,'stimulus_manifest.csv'),'TextType','char');
folder=fullfile(root,'results','matlab_reference'); if ~exist(folder,'dir'), mkdir(folder); end
T=table(); fig=figure('Visible','off','Color','w','Position',[0 0 1600 1100]);
for k=1:height(B)
    j=find(strcmp(M.Type,'nominal_center') & M.Expected_Hz==B.Nominal_Hz(k),1);
    file=fullfile(root,'wav',M.WAV_Relative{j}); info=audioinfo(file); fs=info.SampleRate;
    assert(fs==48000 && info.BitsPerSample==16 && info.NumChannels==1 && info.TotalSamples==10*fs);
    [x,~]=audioread(file,[fs+1 5*fs]); N=numel(x); x=x-mean(x);
    f=(0:N/2)'*fs/N; a=abs(fft(x))/N; a=a(1:N/2+1); a(2:end-1)=2*a(2:end-1);
    E=a.^2/2; E([1 end])=a([1 end]).^2; [~,i]=max(a(2:end)); peak=f(i+1);
    bandEnergy=zeros(height(B),1); for b=1:height(B), bandEnergy(b)=sum(E(f>=B.Lower_Hz(b)&f<B.Upper_Hz(b))); end
    [~,b]=max(bandEnergy); share=100*bandEnergy(k)/sum(E);
    rmsDB=20*log10(sqrt(mean(x.^2))); peakDB=20*log10(max(abs(x)));
    pass=abs(peak-B.Nominal_Hz(k))<=.125 && b==k && share>=99.9 && abs(rmsDB-(-.5-10*log10(2)))<.02 && max(abs(x))<1;
    R=table(B.Nominal_Hz(k),peak,B.Nominal_Hz(b),share,rmsDB,peakDB,pass,'VariableNames',{'Target_Hz','FFT_Peak_Hz','Dominant_Band_Hz','Target_Energy_pct','RMS_dBFS','Sample_Peak_dBFS','Pass'}); if isempty(T), T=R; else, T=[T;R]; end
    subplot(7,5,k); plot(f,20*log10(max(a,1e-8))); set(gca,'XScale','log'); xlim([10 24000]); ylim([-140 5]); grid on; title(sprintf('%g Hz | FFT %g Hz',B.Nominal_Hz(k),peak));
end
print(fig,fullfile(folder,'fft_all_31.png'),'-dpng','-r150'); close(fig); writetable(T,fullfile(folder,'reference_validation.csv')); disp(T); assert(all(T.Pass),'Reference validation failed');
fprintf('PASS: all 31 shipped reference tones. No hardware validation implied.\n');
end
