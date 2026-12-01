"""Generate optional Python equivalents; verify actual WAV PCM independently.
Usage: python tools/long_tones_verify.py [--generate]
Without --generate, never changes WAVs. Requires numpy, scipy, matplotlib.
"""
from pathlib import Path
import argparse,csv,hashlib,wave
import numpy as np
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'wav/tones_120s'; E=ROOT/'evidence/long_120s'
FS=48000; N=FS*120; A=10**(-.5/20)
B=list(csv.DictReader((ROOT/'band_definition.csv').open()))
F=np.array([float(b['Nominal_Hz']) for b in B]); L=np.array([float(b['Lower_Hz']) for b in B]); U=np.array([float(b['Upper_Hz']) for b in B])
parser=argparse.ArgumentParser(); parser.add_argument('--generate',action='store_true'); args=parser.parse_args()
OUT.mkdir(parents=True,exist_ok=True); E.mkdir(parents=True,exist_ok=True)
fig,axes=plt.subplots(7,5,figsize=(17,15),layout='constrained'); axes=axes.ravel()
rows=[]; manifest=[]; matrix=[]
for k,target in enumerate(F):
    name=f'tone_{target:g}Hz_120s.wav'.replace('.5','p5'); path=OUT/name
    if args.generate:
        t=np.arange(N,dtype=np.float64)/FS; y=A*np.sin(2*np.pi*target*t); m=int(.05*FS); r=.5-.5*np.cos(np.pi*np.arange(m)/(m-1)); y[:m]*=r; y[-m:]*=r[::-1]
        pcm=np.rint(y*32768).astype('<i2')
        with wave.open(str(path),'wb') as w: w.setparams((1,2,FS,N,'NONE','not compressed')); w.writeframes(pcm.tobytes())
    raw=path.read_bytes(); digest=hashlib.sha256(raw).hexdigest()
    with wave.open(str(path),'rb') as w:
        assert (w.getnchannels(),w.getsampwidth(),w.getframerate(),w.getnframes())==(1,2,FS,N),name
        x=np.frombuffer(w.readframes(N),dtype='<i2')
    assert len(x)==N
    clips=int(np.count_nonzero((x==-32768)|(x==32767))); p=20*np.log10(np.max(np.abs(x.astype(np.int32)))/32768)
    # Check every second for continuous amplitude; first/last contain 50 ms fades.
    rms_blocks=np.sqrt(np.mean((x.reshape(120,FS).astype(np.float64)/32768)**2,axis=1))
    block_db=20*np.log10(np.maximum(rms_blocks,1e-20)); rms_target=-.5-10*np.log10(2)
    continuity=bool(np.max(np.abs(block_db[1:-1]-rms_target))<=.02 and np.max(np.abs(block_db[[0,-1]]-rms_target))<=.3)
    manifest.append(dict(WAV_Relative='tones_120s/'+name,Expected_Hz=target,Duration_s=120,SampleRate_Hz=FS,Bits=16,Channels=1,NominalPeak_dBFS=-.5,ActualPeak_dBFS=p,ClippedSamples=clips,ContinuityPass=continuity,SHA256=digest))
    for start in (1,58,115):
        y=x[start*FS:(start+4)*FS].astype(np.float64)/32768; y-=y.mean(); n=len(y); f=np.fft.rfftfreq(n,1/FS); a=np.abs(np.fft.rfft(y))/n; a[1:-1]*=2
        e=a*a/2; e[[0,-1]]=a[[0,-1]]**2; be=np.array([e[(f>=lo)&(f<hi)].sum() for lo,hi in zip(L,U)]); pk=f[1+np.argmax(a[1:])]; share=100*be[k]/e.sum(); rms=20*np.log10(np.sqrt(np.mean(y*y)))
        passed=bool(abs(pk-target)<=.125 and np.argmax(be)==k and share>=99.9 and abs(rms-rms_target)<=.02 and clips==0 and continuity)
        rows.append(dict(WAV=name,Target_Hz=target,WindowStart_s=start,FFT_Peak_Hz=pk,Error_Hz=pk-target,DominantBand_Hz=F[np.argmax(be)],TargetEnergy_pct=share,RMS_dBFS=rms,ClippedSamples=clips,ContinuityPass=continuity,Pass=passed,SHA256=digest))
        if start==58:
            ax=axes[k]; ax.semilogx(f[1:],20*np.log10(np.maximum(a[1:],1e-8)),lw=.65); ax.set(xlim=(15,24000),ylim=(-140,5),title=f'{target:g} Hz | FFT {pk:g} Hz'); ax.grid(alpha=.25); matrix.append(10*np.log10(np.maximum(be/e.sum(),1e-15)))
    print(f'{name}: {sum(r["Pass"] for r in rows[-3:])}/3 FFT windows; continuity={continuity}',flush=True)
for ax in axes[len(F):]: ax.axis('off')
fig.suptitle('120 s PCM WAV validation — actual files, 4 s window at 58 s',fontsize=19); fig.supxlabel('Frequency (Hz)'); fig.supylabel('Peak spectrum (dBFS)'); fig.savefig(E/'FFT_all_31_120s.png',dpi=140); plt.close(fig)
fig,ax=plt.subplots(figsize=(12,10),layout='constrained'); im=ax.imshow(matrix,vmin=-120,vmax=0,aspect='auto'); ax.set_xticks(range(len(F)),[f'{v:g}' for v in F],rotation=90); ax.set_yticks(range(len(F)),[f'{v:g}' for v in F]); ax.set(xlabel='Nominal band (Hz)',ylabel='Stimulus (Hz)',title='120 s tones: relative band energy, middle window'); fig.colorbar(im,ax=ax,label='Relative energy (dB)'); fig.savefig(E/'band_energy_matrix_120s.png',dpi=140); plt.close(fig)
for path,data in [(ROOT/'long_stimulus_manifest.csv',manifest),(E/'fft_validation_120s.csv',rows)]:
    with path.open('w',newline='') as h: w=csv.DictWriter(h,fieldnames=list(data[0])); w.writeheader(); w.writerows(data)
report=f'120-second digital stimulus verification\nFiles: {len(manifest)}\nFFT windows: {sum(r["Pass"] for r in rows)}/{len(rows)} PASS\nMax FFT peak error: {max(abs(r["Error_Hz"]) for r in rows)} Hz (bin spacing 0.25 Hz)\nMin target-band energy: {min(r["TargetEnergy_pct"] for r in rows):.9f}%\nClipped samples: {sum(m["ClippedSamples"] for m in manifest)}\nContinuity: {sum(m["ContinuityPass"] for m in manifest)}/{len(manifest)} PASS (1 s RMS checks)\nDuration: 120 s each; aggregate 62 min\nGenerator for bundled long files: Python equivalent of MATLAB source. MATLAB execution not available.\nNo acoustic hardware measurements.\n'
(E/'validation_report_120s.txt').write_text(report); print(report); assert all(r['Pass'] for r in rows)
