"""Generate PCM16 WAVs, then independently reopen and validate their FFTs."""
from pathlib import Path
import csv, wave, hashlib
import numpy as np
from scipy.io import wavfile
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
ROOT=Path(__file__).resolve().parents[1]
FS=48000; LEVEL=-.5; A=10**(LEVEL/20)
B=np.array([20,25,31.5,40,50,63,80,100,125,160,200,250,315,400,500,630,800,1000,1250,1600,2000,2500,3150,4000,5000,6300,8000,10000,12500,16000,20000])
FC=1000*10**(np.arange(-17,14)/10); LO=FC/10**.05; HI=FC*10**.05
P=ROOT/'evidence'; P.mkdir(exist_ok=True); (P/'individual_fft').mkdir(exist_ok=True)
for d in ['wav/tones','wav/diagnostic']: (ROOT/d).mkdir(parents=True,exist_ok=True)
def write_csv(file,cols,rows):
    with open(file,'w',newline='') as h:
        w=csv.writer(h); w.writerow(cols); w.writerows(rows)
def label(f): return f'{int(f):05d}' if f==int(f) else str(f).replace('.','p')
def tone(f,d,a=A):
    t=np.arange(round(d*FS))/FS; y=a*np.sin(2*np.pi*f*t); m=round(.05*FS); r=.5-.5*np.cos(np.linspace(0,np.pi,m)); y[:m]*=r; y[-m:]*=r[::-1]; return y
M=[]
def put(name,x,f,kind,lev):
    pcm=np.clip(np.rint(x*32768),-32768,32767).astype(np.int16); wavfile.write(ROOT/'wav'/name,FS,pcm); M.append((name,f,len(x)/FS,kind,lev))
for f in B: put(f'tones/tone_{label(f)}Hz_10s.wav',tone(f,10),f,'nominal_center',LEVEL)
for f in [1000,1600,4000,10000,20000]: put(f'diagnostic/nominal_{f:05d}Hz_120s.wav',tone(f,120),f,'nominal_long',LEVEL)
for lev in [-30,-18,-12,-6]: put(f'diagnostic/level_01000Hz_m{-lev:02d}dBFS_10s.wav',tone(1000,10,10**(lev/20)),1000,'level_step',lev)
put('diagnostic/silence_30s.wav',np.zeros(30*FS),np.nan,'silence',-np.inf)
put('diagnostic/two_tone_1000_4000Hz_10s.wav',(tone(1000,10)+tone(4000,10))/2,np.nan,'two_tone',np.nan)
seq=np.zeros(217*FS); schedule=[]
for i,f in enumerate(B):
    seq[i*7*FS:(i*7+5)*FS]=tone(f,5); schedule.append((f,f,i*7,i*7+5))
put('diagnostic/sequence_all_bands_217s.wav',seq,np.nan,'sequence',LEVEL); del seq
write_csv(ROOT/'band_definition.csv',['Nominal_Hz','Exact_Hz','Lower_Hz','Upper_Hz','B200_Core'],zip(B,FC,LO,HI,(B>=63)&(B<=8000)))
write_csv(ROOT/'sequence_schedule.csv',['Nominal_Hz','Stimulus_Hz','ToneStart_s','ToneEnd_s'],schedule)
write_csv(ROOT/'stimulus_manifest.csv',['WAV_Relative','Expected_Hz','Duration_s','Type','Peak_dBFS'],M)
# independent verification of serialized samples; steady 4s window, rectangular, coherent nominal tones.
def fft_check(x,targets,lev):
    x=x.astype(float)/32768; x=x-x.mean(); n=len(x); fr=np.fft.rfftfreq(n,1/FS); spec=np.abs(np.fft.rfft(x))/n; spec[1:-1]*=2; e=spec**2/2; e[[0,-1]]=spec[[0,-1]]**2
    band=np.array([e[(fr>=l)&(fr<h)].sum() for l,h in zip(LO,HI)]); total=e.sum(); peak=fr[np.argmax(spec[1:])+1]; rms=20*np.log10(max(np.sqrt(np.mean(x*x)),1e-15)); pk=20*np.log10(max(np.max(abs(x)),1e-15)); dom=B[band.argmax()]; share=100*sum(band[np.where(B==f)[0][0]] for f in targets)/total if total else 0
    ok=abs(peak-targets[0])<=.125 and dom==targets[0] and share>=99.9 and abs(rms-(lev-10*np.log10(2)))<.02 if len(targets)==1 else share>=99.9 and all(abs(fr[np.argmax(spec[(fr>=f-1)&(fr<=f+1)])+np.where(fr>=f-1)[0][0]]-f)<=.125 for f in targets) and abs(rms-(LEVEL-10*np.log10(4)))<.02
    return fr,spec,band,(peak,dom,share,rms,pk,bool(ok))
rows=[]; matrix=[]; overview, axes=plt.subplots(7,5,figsize=(18,17),layout='constrained'); axs=axes.ravel(); count=0
for name,f,d,kind,lev in M:
    path=ROOT/'wav'/name; fs,x=wavfile.read(path); assert fs==FS and x.dtype==np.int16 and x.ndim==1 and len(x)==round(d*FS) and not np.any((x==-32768)|(x==32767)),name
    digest=hashlib.sha256(path.read_bytes()).hexdigest()
    if kind=='sequence': windows=[(f,x[round((start+.5)*FS):round((start+4.5)*FS)],LEVEL) for f,_,start,end in schedule]
    elif kind=='silence': assert not np.any(x); rows.append([name,'silence',0,'','','',-300,-300,True,digest]); continue
    else: windows=[(f,x[FS:5*FS],lev)]
    for target,y,level in windows:
        targets=[1000,4000] if kind=='two_tone' else [target]; fr,spec,band,metrics=fft_check(y,targets,level); peak,dom,share,rms,pk,ok=metrics; assert ok,(name,target,metrics)
        rows.append([name,kind,'+'.join(map(str,targets)),peak,dom,share,rms,pk,ok,digest])
        if kind=='nominal_center':
            db=20*np.log10(np.maximum(spec,1e-8)); ax=axs[count]; ax.plot(fr[1:],db[1:],lw=.65); ax.set(xscale='log',xlim=(10,24000),ylim=(-140,5),title=f'{target:g} Hz | FFT {peak:g} Hz'); ax.grid(alpha=.25); matrix.append(10*np.log10(np.maximum(band/band.max(),1e-14)))
            fig,(a,b)=plt.subplots(2,1,figsize=(10,6),layout='constrained'); a.plot(fr[1:],db[1:],lw=.7); a.set(xscale='log',xlim=(10,24000),ylim=(-140,5),ylabel='Amplitude (dBFS peak)',xlabel='Frequency (Hz)',title=f'Actual PCM16 WAV FFT | Target {target:g} Hz | Peak {peak:g} Hz'); a.grid(alpha=.3); a.axvline(peak,ls='--',lw=.7); b.plot(fr,db,lw=.8); b.set(xlim=(max(0,target*.85),min(24000,target*1.15)),ylim=(-120,5),xlabel='Frequency (Hz)',ylabel='Amplitude (dBFS peak)',title=f'Zoom | Target-band energy {share:.6f}% | RMS {rms:.3f} dBFS'); b.grid(alpha=.3); fig.savefig(P/'individual_fft'/f'FFT_{label(target)}Hz.png',dpi=110); plt.close(fig); count+=1
for ax in axs[count:]: ax.axis('off')
overview.suptitle('FFT validation of 31 actual PCM16 WAV files | 48 kHz | 4 s window | 0.25 Hz bins',fontsize=17); overview.supxlabel('Frequency (Hz, logarithmic)'); overview.supylabel('Amplitude (dBFS peak)'); overview.savefig(P/'FFT_all_31.png',dpi=140); plt.close(overview)
fig,ax=plt.subplots(figsize=(11,10),layout='constrained'); im=ax.imshow(matrix,vmin=-100,vmax=0,cmap='viridis',aspect='equal'); ax.set(xticks=range(31),yticks=range(31),xticklabels=[f'{f:g}' for f in B],yticklabels=[f'{f:g}' for f in B],xlabel='Detected 1/3-octave band (Hz)',ylabel='Played nominal tone (Hz)',title='Measured digital band energy relative to strongest band'); ax.tick_params(axis='x',rotation=90); fig.colorbar(im,ax=ax,label='Relative band energy (dB)'); fig.savefig(P/'band_energy_matrix.png',dpi=150); plt.close(fig)
write_csv(P/'fft_validation.csv',['WAV','Type','Target_Hz','FFT_Peak_Hz','Dominant_Band_Hz','Target_Energy_pct','RMS_dBFS','Sample_Peak_dBFS','Pass','SHA256'],rows)
core=[r for r in rows if r[1]=='nominal_center']; report=f'''DIGITAL WAV VALIDATION: PASS\nWAV files: {len(M)}\nIndividual nominal tones: {len(core)}\nSequence segments: {len(schedule)}\nValidation rows: {len(rows)}\nSample rate: 48000 Hz, mono signed PCM16\nNominal amplitude coefficient: {A:.9f} (-0.5 dBFS peak)\nMinimum target-band energy (31 nominal tones): {min(r[5] for r in core):.9f}%\nMaximum absolute FFT peak error: {max(abs(float(r[2])-r[3]) for r in core):.6f} Hz\nSteady RMS range: {min(r[6] for r in core):.6f} to {max(r[6] for r in core):.6f} dBFS\nNo full-scale clipped samples in any WAV.\nFFT: actual serialized WAV samples, 4 s coherent window, 0.25 Hz spacing.\nMATLAB code not executed here. Acoustic output and microphone not tested.\n'''; (ROOT/'validation_report.txt').write_text(report); print(report)
