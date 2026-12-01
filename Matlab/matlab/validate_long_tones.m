function T=validate_long_tones()
% Read actual disk WAV, validate duration, full-file clipping and 3 FFT windows.
root=fileparts(fileparts(mfilename('fullpath'))); B=band_definition();
out=fullfile(root,'results','matlab_long_120s'); if ~exist(out,'dir'), mkdir(out); end
starts=[1 58 115]; T=table();
fig=figure('Visible','off','Color','w','Position',[0 0 1600 1150]);
for k=1:height(B)
    target=B.Nominal_Hz(k); name=sprintf('tone_%sHz_120s.wav',strrep(sprintf('%g',target),'.','p'));
    file=fullfile(root,'wav','tones_120s',name); I=audioinfo(file); fs=I.SampleRate;
    assert(fs==48000 && I.TotalSamples==120*fs && I.BitsPerSample==16 && I.NumChannels==1,'Invalid WAV format: %s',name);
    x=audioread(file,'native'); clips=sum(x==intmax('int16') | x==intmin('int16'));
    block=reshape(double(x)/32768,fs,120); blockdb=20*log10(max(sqrt(mean(block.^2,1)),1e-20));
    nominalRMS=-.5-10*log10(2); continuity=all(abs(blockdb(2:end-1)-nominalRMS)<=.02) && all(abs(blockdb([1 end])-nominalRMS)<=.3); clear block;
    for s=starts
        y=double(x(s*fs+(1:4*fs)))/32768; y=y-mean(y); N=numel(y);
        a=abs(fft(y))/N; a=a(1:N/2+1); a(2:end-1)=2*a(2:end-1);
        f=(0:N/2)'*fs/N; e=a.^2/2; e([1 end])=a([1 end]).^2;
        [~,j]=max(a(2:end)); pk=f(j+1);
        be=zeros(height(B),1); for b=1:height(B), be(b)=sum(e(f>=B.Lower_Hz(b)&f<B.Upper_Hz(b))); end
        [~,b]=max(be); share=100*be(k)/sum(e); rmsdb=20*log10(sqrt(mean(y.^2)));
        pass=abs(pk-target)<=.125 && b==k && share>=99.9 && abs(rmsdb-(-.5-10*log10(2)))<=.02 && clips==0 && continuity;
        R=table({name},target,s,pk,B.Nominal_Hz(b),share,rmsdb,clips,continuity,pass,'VariableNames',{'WAV','Target_Hz','WindowStart_s','FFT_Peak_Hz','DominantBand_Hz','TargetEnergy_pct','RMS_dBFS','ClippedSamples','ContinuityPass','Pass'});
        if isempty(T), T=R; else, T=[T;R]; end
        if s==58
            subplot(7,5,k); semilogx(f(2:end),20*log10(max(a(2:end),1e-8))); xlim([10 24000]); ylim([-140 5]); grid on; title(sprintf('%g Hz | FFT %g Hz',target,pk));
        end
    end
end
writetable(T,fullfile(out,'fft_validation_120s.csv'));
print(fig,fullfile(out,'FFT_all_31_120s.png'),'-dpng','-r150'); close(fig);
assert(all(T.Pass),'Long tone validation failed'); fprintf('PASS: %d/%d FFT windows, 31 WAVs. Digital validation only.\n',sum(T.Pass),height(T));
end
