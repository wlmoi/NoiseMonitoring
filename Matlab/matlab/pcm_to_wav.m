function pcm_to_wav(inputFile,outputFile,fs,validBits,rightShift)
% One signed decimal integer per CSV/TXT row, no header; mono, chronological.
% Or .bin: signed little-endian int32 words, mono, chronological.
% validBits = effective signed PCM width, rightShift = padding LSB count.
% Example: pcm_to_wav('capture.bin','capture.wav',48000,24,8)
% Use shift 8 ONLY if the actual capture stores signed 24-bit left-justified
% samples in 32-bit words. For signed right-justified PCM24 use shift 0.
% Does not guess byte ordering, slot selection, actual sample rate or scaling.
assert(isscalar(fs)&&fs>0&&mod(fs,1)==0,'Invalid sample rate');
assert(ismember(validBits,[16 24 32]) && ismember(rightShift,0:32-validBits),'Invalid width or shift');
[~,~,ext]=fileparts(inputFile);
if strcmpi(ext,'.bin')
    fid=fopen(inputFile,'r','ieee-le'); assert(fid>=0,'Cannot open binary'); c=onCleanup(@()fclose(fid));
    v=fread(fid,Inf,'int32=>double');
else
    v=readmatrix(inputFile); assert(isvector(v),'Use a single column of signed samples'); v=v(:);
end
assert(~isempty(v)&&all(isfinite(v))&&all(v==fix(v))&&all(v>=-2^31 & v<=2^31-1),'Invalid signed integer samples');
if rightShift>0 && any(mod(v,2^rightShift)~=0), warning('Discarded LSBs are nonzero: verify actual I2S alignment'); end
v=floor(v/2^rightShift); assert(all(v>=-2^(validBits-1)&v<2^(validBits-1)),'Out of range: verify signedness and shift');
x=v/2^(validBits-1);
% MATLAB WAV output 32-bit may use float; 24-bit preserves 24-bit input.
audiowrite(outputFile,x,fs,'BitsPerSample',min(validBits,24));
fprintf('Saved %d samples, Fs=%d Hz, no peak normalization.\n',numel(x),fs);
end
